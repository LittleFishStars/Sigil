// 宿主桥：多 worker 线程，每个 worker 独立解释器实例（状态隔离），RPC 输出加锁
#include "bridge.hpp"
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <iostream>
#include <mutex>
#include <sstream>
#include <thread>

namespace sigil {

namespace {

/* ── JSON ── */
std::string jsonEscape(const std::string &s) {
	std::string out;
	out.reserve(s.size() + 8);
	for (unsigned char c : s) {
		switch (c) {
		case '"': out += "\\\""; break;
		case '\\': out += "\\\\"; break;
		case '\n': out += "\\n"; break;
		case '\r': out += "\\r"; break;
		case '\t': out += "\\t"; break;
		default:
			if (c < 0x20) {
				char buf[8];
				std::snprintf(buf, sizeof buf, "\\u%04x", c);
				out += buf;
			} else out += (char)c;
		}
	}
	return out;
}

struct Parser {
	const std::string &s;
	size_t i = 0;
	explicit Parser(const std::string &src) : s(src) {}
	void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) i++; }
	bool lit(const char *t) {
		ws();
		const size_t n = std::strlen(t);
		if (s.compare(i, n, t) == 0) { i += n; return true; }
		return false;
	}
	bool str(std::string &out) {
		ws();
		if (i >= s.size() || s[i] != '"') return false;
		i++;
		out.clear();
		while (i < s.size() && s[i] != '"') {
			if (s[i] == '\\' && i + 1 < s.size()) {
				const char c = s[i + 1];
				out += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c;
				i += 2;
			} else out += s[i++];
		}
		if (i < s.size()) i++;
		return true;
	}
	bool value(V &out);
	bool array(std::vector<V> &out) {
		ws();
		if (i >= s.size() || s[i] != '[') return false;
		i++;
		ws();
		if (i < s.size() && s[i] == ']') { i++; return true; }
		while (i < s.size()) {
			V v;
			if (!value(v)) return false;
			out.push_back(v);
			ws();
			if (i < s.size() && s[i] == ',') { i++; continue; }
			if (i < s.size() && s[i] == ']') { i++; return true; }
			return false;
		}
		return false;
	}
};

bool Parser::value(V &out) {
	ws();
	if (i >= s.size()) return false;
	if (s[i] == '"') { std::string t; if (!str(t)) return false; out = vstr(t); return true; }
	if (s[i] == '[') { std::vector<V> items; if (!array(items)) return false; out = vlist(items); return true; }
	if (lit("true")) { out = vbool(true); return true; }
	if (lit("false")) { out = vbool(false); return true; }
	if (lit("null")) { out = vnull(); return true; }
	const size_t start = i;
	while (i < s.size() && (std::isdigit((unsigned char)s[i]) || s[i] == '-' || s[i] == '+' ||
	                        s[i] == '.' || s[i] == 'e' || s[i] == 'E')) i++;
	if (i == start) return false;
	const std::string num = s.substr(start, i - start);
	if (num.find('.') != std::string::npos || num.find('e') != std::string::npos ||
	    num.find('E') != std::string::npos)
		out = vnum(std::stod(num));
	else
		out = vint(BigInt(num));
	return true;
}

struct Event {
	std::string name;
	std::vector<V> args;
	std::string key; // 会话 key：同一个 key 永远落到同一个 worker，保证顺序
};

/* 一个 worker = 一套解释器世界（全局状态独立），配一个事件队列 */
struct Worker {
	std::shared_ptr<Host> host;
	std::unique_ptr<Interp> interp;
	std::deque<Event> queue;
	std::mutex m;
	std::condition_variable cv;
	std::thread th;
	bool stop = false;
	std::atomic<bool> *globalStop = nullptr;
};

std::mutex g_outMu; // RPC 输出不能交错
bool g_verbose = false;

void emitLine(const std::string &line) {
	std::lock_guard<std::mutex> lk(g_outMu);
	std::cout << line << std::endl;
}

} // namespace

std::string toJson(const V &v) {
	if (!v) return "null";
	if (auto s = std::dynamic_pointer_cast<StrV>(v)) return "\"" + jsonEscape(s->value) + "\"";
	if (auto b = std::dynamic_pointer_cast<BoolV>(v)) return b->value ? "true" : "false";
	if (auto n = std::dynamic_pointer_cast<NumV>(v)) return n->str();
	if (auto l = std::dynamic_pointer_cast<ListV>(v)) {
		std::string out = "[";
		for (size_t i = 0; i < l->items.size(); i++) {
			if (i) out += ",";
			out += toJson(l->items[i]);
		}
		return out + "]";
	}
	if (auto d = std::dynamic_pointer_cast<DictV>(v)) {
		std::string out = "{";
		bool first = true;
		for (auto &kv : d->entries) {
			if (!first) out += ",";
			first = false;
			if (auto k = std::dynamic_pointer_cast<StrV>(kv.first)) out += "\"" + jsonEscape(k->value) + "\"";
			else out += "\"" + jsonEscape(kv.first->str()) + "\"";
			out += ":" + toJson(kv.second);
		}
		return out + "}";
	}
	if (std::dynamic_pointer_cast<NullV>(v)) return "null";
	return "\"" + jsonEscape(v->str()) + "\"";
}

int runServe(Interp &interp, const std::shared_ptr<Host> &host, const std::string &source,
             const std::string &filename, int workers, long maxSteps) {
	(void)interp;
	(void)host;
	workers = std::max(1, workers);
	std::atomic<bool> stop{false};
	std::vector<std::unique_ptr<Worker>> pool;
	pool.reserve((size_t)workers);

	// 所有 worker 共享同一个 Host（同一份触发器表）与同一个全局作用域；
	// worker 0 负责把脚本跑一遍（产生声明、@main、Object 类），其余 worker 直接复用。
	auto sharedHost = std::make_shared<Host>();
	sharedHost->fallback = [](const std::string &name, const std::vector<V> &args,
	                          const std::map<std::string, V> &) -> V {
		std::string line = "{\"rpc\":\"" + name + "\",\"args\":[";
		for (size_t k = 0; k < args.size(); k++) {
			if (k) line += ",";
			line += toJson(args[k]);
		}
		line += "]}";
		emitLine(line);
		return vnull();
	};

	std::shared_ptr<Scope> sharedGlobals;
	for (int i = 0; i < workers; i++) {
		auto w = std::make_unique<Worker>();
		w->globalStop = &stop;
		w->host = sharedHost;
		w->interp = std::make_unique<Interp>(sharedHost, sharedGlobals);
		if (maxSteps > 0) w->interp->setMaxSteps(maxSteps);
		if (i == 0) {
			try {
				sharedGlobals = w->interp->globals();
				w->interp->run(source, filename);
			} catch (const SigilThrow &e) {
				emitLine("{\"error\":\"" + jsonEscape(e.message) + "\"}");
				return 1;
			}
			if (w->interp->quit()) return 0;
		} else {
			sharedGlobals = w->interp->globals(); // 复用同一份全局
		}
		pool.push_back(std::move(w));
	}

	for (auto &w : pool) {
		Worker *wp = w.get();
		wp->th = std::thread([wp]() {
			while (true) {
				Event ev;
				{
					std::unique_lock<std::mutex> lk(wp->m);
					wp->cv.wait(lk, [wp]() { return wp->stop || !wp->queue.empty(); });
					if (wp->queue.empty()) {
						if (wp->stop) return;
						continue;
					}
					ev = std::move(wp->queue.front());
					wp->queue.pop_front();
				}
				auto it = wp->host->triggers.find(ev.name);
				if (it == wp->host->triggers.end()) continue;
				for (auto &tr : it->second) {
					wp->interp->resetSteps(); // 每个事件独立步数配额
					try {
						wp->interp->invokeTrigger(tr, ev.args);
					} catch (const QuitSignal &) {
						wp->globalStop->store(true);
						return;
					} catch (const SigilThrow &e) {
						emitLine("{\"error\":\"" + jsonEscape(e.message) + "\"}");
					}
				}
			}
		});
	}

	// 主线程：读 stdin，轮询分发到各 worker（同一会话的先后顺序由宿主保证）
	std::string line;
	size_t next = 0;
	while (!stop.load() && std::getline(std::cin, line)) {
		if (line.empty()) continue;
		Parser p(line);
		std::string eventName, eventKey;
		std::vector<V> args;
		bool ok = false;
		if (p.lit("{")) {
			while (true) {
				std::string k;
				if (!p.str(k)) break;
				p.ws();
				if (p.i < line.size() && line[p.i] == ':') p.i++;
				if (k == "event") {
					p.str(eventName);
					ok = true;
				} else if (k == "args") {
					p.array(args);
				} else if (k == "key") {
					p.str(eventKey);
				} else {
					V skip;
					p.value(skip);
				}
				p.ws();
				if (p.i < line.size() && line[p.i] == ',') { p.i++; continue; }
				break;
			}
		}
		if (!ok) continue;
		// 带 key 的按哈希亲和（同一会话串行）；没带 key 的轮询
		size_t slot;
		if (!eventKey.empty()) slot = std::hash<std::string>{}(eventKey) % pool.size();
		else { slot = next % pool.size(); next++; }
		Worker *w = pool[slot].get();
		{
			std::lock_guard<std::mutex> lk(w->m);
			w->queue.push_back(Event{eventName, args, eventKey});
		}
		w->cv.notify_one();
	}

	for (auto &w : pool) {
		{
			std::lock_guard<std::mutex> lk(w->m);
			w->stop = true;
		}
		w->cv.notify_all();
	}
	for (auto &w : pool) if (w->th.joinable()) w->th.join();
	return 0;
}

} // namespace sigil
