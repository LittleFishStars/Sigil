// 宿主桥：多 worker 线程，每个 worker 独立解释器实例（状态隔离），RPC 输出加锁
#include "bridge.hpp"
#include "header.hpp"
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <iostream>
#include <mutex>
#include <sstream>
#include <future>
#include <thread>
#include <chrono>
#include <algorithm>
#include <set>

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

void appendUtf8(std::string &out, unsigned cp) {
	if (cp < 0x80) out += (char)cp;
	else if (cp < 0x800) {
		out += (char)(0xC0 | (cp >> 6));
		out += (char)(0x80 | (cp & 0x3F));
	} else if (cp < 0x10000) {
		out += (char)(0xE0 | (cp >> 12));
		out += (char)(0x80 | ((cp >> 6) & 0x3F));
		out += (char)(0x80 | (cp & 0x3F));
	} else {
		out += (char)(0xF0 | (cp >> 18));
		out += (char)(0x80 | ((cp >> 12) & 0x3F));
		out += (char)(0x80 | ((cp >> 6) & 0x3F));
		out += (char)(0x80 | (cp & 0x3F));
	}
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
				if (c == 'u' && i + 5 < s.size()) {
					unsigned cp = (unsigned)std::stoul(s.substr(i + 2, 4), nullptr, 16);
					i += 6;
					// UTF-16 代理对
					if (cp >= 0xD800 && cp <= 0xDBFF && i + 5 < s.size() && s[i] == '\\' && s[i + 1] == 'u') {
						const unsigned low = (unsigned)std::stoul(s.substr(i + 2, 4), nullptr, 16);
						if (low >= 0xDC00 && low <= 0xDFFF) {
							cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
							i += 6;
						}
					}
					appendUtf8(out, cp);
				} else {
					out += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c;
					i += 2;
				}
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
};

/** 同步 RPC：脚本调用 @xxx 时发请求并阻塞等宿主回包 */
struct RpcHub {
	std::mutex m;
	std::condition_variable cv;
	struct Reply {
		bool ready = false;
		bool failed = false;
		V value;
		std::string error;
	};
	std::map<long long, Reply> pending;
	long long nextId = 1;

	long long begin() {
		std::lock_guard<std::mutex> lk(m);
		return nextId++;
	}
	void deliver(long long id, V value, const std::string &error) {
		{
			std::lock_guard<std::mutex> lk(m);
			auto &slot = pending[id];
			slot.ready = true;
			slot.failed = !error.empty();
			slot.value = value;
			slot.error = error;
		}
		cv.notify_all();
	}
	bool wait(long long id, Reply &out, int timeoutSec) {
		std::unique_lock<std::mutex> lk(m);
		const bool ok = cv.wait_for(lk, std::chrono::seconds(timeoutSec),
		                            [&] { return pending.count(id) && pending[id].ready; });
		if (!ok) return false;
		out = pending[id];
		pending.erase(id);
		return true;
	}
};

/** 当前线程正在处理的会话 token（RPC 请求会带上它，宿主据此确定会话上下文） */
thread_local std::string t_currentToken;

/** 每个 token 一条队列：同 token 串行（保证顺序），不同 token 各自起线程并发 */
struct TokenLane {
	std::deque<Event> queue;
	bool busy = false;
	std::string token; // 真实 token；无 token 事件为空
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
             const std::string &filename, int maxConcurrency, long maxSteps) {
	(void)interp;
	(void)host;
	(void)maxConcurrency; // 已改为按 token 分道、不限总并发；参数保留兼容

	// 所有线程共享同一个 Host（触发器表）与同一份全局作用域
	auto sharedHost = std::make_shared<Host>();
	RpcHub hub;
	sharedHost->fallback = [&hub](const std::string &name, const std::vector<V> &args,
	                              const std::map<std::string, V> &named) -> V {
		const long long id = hub.begin();
		std::string line = "{\"rpc\":\"" + name + "\",\"id\":" + std::to_string(id) + ",\"args\":[";
		for (size_t k = 0; k < args.size(); k++) {
			if (k) line += ",";
			line += toJson(args[k]);
		}
		line += "]";
		// 命名实参也要发给宿主：宿主实现按参数名取值
		if (!named.empty()) {
			line += ",\"named\":{";
			bool first = true;
			for (const auto &[key, value] : named) {
				if (!first) line += ",";
				first = false;
				line += "\"" + jsonEscape(key) + "\":" + toJson(value);
			}
			line += "}";
		}
		if (!t_currentToken.empty()) line += ",\"token\":\"" + jsonEscape(t_currentToken) + "\"";
		line += "}";
		emitLine(line);
		RpcHub::Reply reply;
		if (!hub.wait(id, reply, 120))
			throw SigilThrow{vnull(), ErrKind::Runtime, "宿主没有响应 @" + name};
		if (reply.failed) throw SigilThrow{vnull(), ErrKind::Runtime, reply.error};
		return reply.value;
	};

	// ① 启动：主线程扫描整个脚本，只做声明与触发器注册
	Interp mainInterp(sharedHost);
	if (maxSteps > 0) mainInterp.setMaxSteps(maxSteps);
	try {
		mainInterp.runDeclarations(source, filename);
	} catch (const SigilThrow &e) {
		emitLine("{\"error\":\"" + jsonEscape(e.message) + "\"}");
		return 1;
	}

	// ①½ 读头文件：校验脚本里的 when/@导出 与声明一致（多声明不算错，缺声明告警）
	try {
		const auto pos = filename.find_last_of('/');
		const std::string baseDir = pos == std::string::npos ? std::string(".") : filename.substr(0, pos);
		auto decls = loadHeadersFor(mainInterp, source, filename);
		(void)baseDir;
		std::set<std::string> declaredTriggers, declaredExports;
		for (auto &d : decls) {
			if (getenv("SIGIL_HDR_DEBUG"))
				std::cerr << "[chk] 头文件声明 " << (d.isTrigger ? "~@" : "@") << d.name << "\n";
			(d.isTrigger ? declaredTriggers : declaredExports).insert(d.name);
		}
		std::set<std::string> scriptTriggers, scriptExports;
		for (auto &[name, _] : sharedHost->triggers) {
			if (getenv("SIGIL_HDR_DEBUG")) std::cerr << "[chk] 脚本触发器 @" << name << "\n";
			scriptTriggers.insert(name);
		}
		for (auto &[name, _] : sharedHost->exports) scriptExports.insert(name);
		for (auto &name : scriptTriggers)
			if (!declaredTriggers.empty() && !declaredTriggers.count(name))
				emitLine("{\"error\":\"脚本里的 when @" + jsonEscape(name) + " 没有在头文件里用 ~@ 声明\"}");
		for (auto &name : scriptExports)
			if (!declaredExports.empty() && !declaredExports.count(name) && name != "quit" && name != "log" && name != "print")
				emitLine("{\"error\":\"脚本里的 @" + jsonEscape(name) + " 没有在头文件里声明\"}");
	} catch (const std::exception &e) {
		emitLine("{\"error\":\"" + jsonEscape(std::string(e.what())) + "\"}");
		return 1;
	}
	auto sharedGlobals = mainInterp.globals();

	// ② @main 在主线程执行（不存在就跳过）
	try {
		mainInterp.resetSteps();
		mainInterp.triggerByName("main", {vlist({})});
	} catch (const QuitSignal &) {
		return 0;
	} catch (const SigilThrow &e) {
		emitLine("{\"error\":\"" + jsonEscape(e.message) + "\"}");
	}
	if (mainInterp.quit()) return 0;

	// ③ 事件循环：每个事件临时起一个线程执行（全局变量已加锁，各线程局部状态独立）
	std::atomic<bool> stop{false};
	std::atomic<int> running{0};
	std::mutex outMutex;
	std::vector<std::future<void>> tasks;
	std::mutex tokensMu;
	std::map<std::string, TokenLane> tokens;
	unsigned long long nextAnon = 0;

	std::string line;
	while (!stop.load() && std::getline(std::cin, line)) {
		if (line.empty()) continue;
		Parser p(line);
		std::string eventName, eventToken;
		std::vector<V> args;
		long long replyId = -1;
		V replyValue;
		std::string replyError;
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
				} else if (k == "token" || k == "key") {
					p.str(eventToken);
				} else if (k == "result") {
					V n;
					p.value(n);
					if (auto num = std::dynamic_pointer_cast<NumV>(n)) replyId = num->asLong();
				} else if (k == "value") {
					p.value(replyValue);
				} else if (k == "error") {
					if (!p.str(replyError)) { V skip; p.value(skip); }
				} else {
					V skip;
					p.value(skip);
				}
				p.ws();
				if (p.i < line.size() && line[p.i] == ',') { p.i++; continue; }
				break;
			}
		}
		if (replyId >= 0) {
			hub.deliver(replyId, replyValue, replyError);
			continue;
		}
		if (!ok) continue;

		// 同 token 串行、不同 token 并发。没有 token 的事件视为独立，直接单独起线程。
		std::string lane = eventToken;
		if (lane.empty()) lane = "\x01anon-" + std::to_string(nextAnon++);

		bool spawn = false;
		{
			std::lock_guard<std::mutex> lk(tokensMu);
			auto &slot = tokens[lane];
			slot.queue.push_back(Event{eventName, args});
			if (!eventToken.empty()) slot.token = eventToken;
			if (!slot.busy) {
				slot.busy = true;
				spawn = true;
			}
		}
		if (spawn) {
			running++;
			tasks.push_back(std::async(std::launch::async,
			                           [sharedHost, sharedGlobals, maxSteps, lane, &stop, &running,
			                            &tokensMu, &tokens]() {
				Interp worker(sharedHost, sharedGlobals);
				if (maxSteps > 0) worker.setMaxSteps(maxSteps);
				std::string laneToken;
				{
					std::lock_guard<std::mutex> lk(tokensMu);
					laneToken = tokens[lane].token;
				}
				while (!stop.load()) {
					Event e;
					{
						std::lock_guard<std::mutex> lk(tokensMu);
						auto &slot = tokens[lane];
						if (slot.queue.empty()) {
							slot.busy = false;
							break;
						}
						e = std::move(slot.queue.front());
						slot.queue.pop_front();
					}
					t_currentToken = laneToken; // RPC 请求带上会话 token
					auto it = sharedHost->triggers.find(e.name);
					if (it == sharedHost->triggers.end()) continue;
					for (auto &tr : it->second) {
						worker.resetSteps(); // 每个事件独立步数配额
						try {
							worker.invokeTrigger(tr, e.args);
						} catch (const QuitSignal &) {
							stop.store(true);
							break;
						} catch (const SigilThrow &ex) {
							emitLine("{\"error\":\"" + jsonEscape(ex.message) + "\"}");
						}
					}
				}
				running--;
			}));
		}

		// 顺手回收已完成的任务，避免 vector 无限增长
		tasks.erase(std::remove_if(tasks.begin(), tasks.end(),
		                           [](std::future<void> &f) {
			                           return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
		                           }),
		            tasks.end());
	}

	for (auto &f : tasks) f.wait();
	return 0;
}

} // namespace sigil
