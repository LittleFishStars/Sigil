// 宿主桥：stdout 输出 RPC（{"rpc":..}），stdin 读事件（{"event":..}）
#include "bridge.hpp"
#include <cstdio>
#include <iostream>
#include <sstream>

namespace sigil {

namespace {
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

/* 极简 JSON 解析：只认 {"event":"名字","args":[...]} 这一种形状 */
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
	// 数字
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
             const std::string &filename) {
	// 未注册的 @导出：把调用以 RPC 形式交给宿主（fire-and-forget）
	host->fallback = [](const std::string &name, const std::vector<V> &args,
	                    const std::map<std::string, V> &) -> V {
		std::string line = "{\"rpc\":\"" + name + "\",\"args\":[";
		for (size_t i = 0; i < args.size(); i++) {
			if (i) line += ",";
			line += toJson(args[i]);
		}
		line += "]}";
		std::cout << line << std::endl;
		return vnull();
	};

	try {
		interp.run(source, filename);
	} catch (const SigilThrow &e) {
		std::cout << "{\"error\":\"" << e.message << "\"}" << std::endl;
		return 1;
	}
	if (interp.quit()) return 0; // 启动阶段就 @quit()

	// 事件循环：stdin 每行一个 {"event":"名字","args":[...]}
	std::string line;
	while (std::getline(std::cin, line)) {
		if (line.empty()) continue;
		Parser p(line);
		std::string key, eventName;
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
		auto it = host->triggers.find(eventName);
		if (it == host->triggers.end()) continue;
		for (auto &[params, handler] : it->second) {
			interp.resetSteps(); // 每个事件独立配额
			try {
				handler(args);
			} catch (const QuitSignal &) {
				return 0; // 事件里 @quit()：正常退出
			} catch (const SigilThrow &e) {
				std::cout << "{\"error\":\"" << e.message << "\"}" << std::endl;
			}
		}
	}
	return 0;
}

} // namespace sigil
