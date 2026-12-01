// 头文件解析实现：用 SigilHeader 语法解析 .sigh，登记导出与触发器声明
#include "header.hpp"
// values.hpp 为了 boost 定义了宏 EOF；生成的 parser 头文件里有 EOF() 方法。
// 包一层 push_macro/pop_macro，包含完再恢复，互不影响。
#undef EOF
#include "SigilHeaderLexer.h"
#include "SigilHeaderParser.h"
// 本 TU 不用 boost，不需要恢复 EOF 宏
#include "antlr4-runtime.h"
#include <algorithm>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace sigil {

namespace {
/** 解析一行 /// 文档注释：:name text 进参数表，其余进总说明 */
void parseDocLine(const std::string &raw, std::string &summary, std::map<std::string, std::string> &params) {
	std::string line = raw;
	if (line.rfind("///", 0) == 0) line = line.substr(3);
	if (!line.empty() && line[0] == ' ') line = line.substr(1);
	while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
	const auto pos = line.find(':');
	if (pos != std::string::npos) {
		size_t k = pos + 1;
		const size_t nameStart = k;
		while (k < line.size() && (std::isalnum((unsigned char)line[k]) || line[k] == '_')) k++;
		if (k > nameStart) {
			const std::string name = line.substr(nameStart, k - nameStart);
			size_t v = k;
			while (v < line.size() && (line[v] == ' ' || line[v] == '\t')) v++;
			const std::string value = line.substr(v);
			params[name] = params.count(name) ? params[name] + " " + value : value;
			return;
		}
	}
	summary = summary.empty() ? line : summary + " " + line;
}
} // namespace

std::vector<HeaderDecl> parseHeader(const std::string &source, const std::string &filename) {
	antlr4::ANTLRInputStream input(source);
	SigilHeaderLexer lexer(&input);
	antlr4::CommonTokenStream headerTokens(&lexer);
	SigilHeaderParser parser(&headerTokens);
	struct Err final : antlr4::BaseErrorListener {
		std::string message;
		std::string file;
		void syntaxError(antlr4::Recognizer *, antlr4::Token *bad, size_t line, size_t col,
		                 const std::string &, std::exception_ptr) override {
			if (message.empty()) message = file + ":" + std::to_string(line) + ":" + std::to_string(col) +
			                              " 头文件语法错误（" + (bad ? bad->getText() : "?") + " 附近）";
		}
	} listener;
	listener.file = filename;
	lexer.removeErrorListeners();
	parser.removeErrorListeners();
	lexer.addErrorListener(&listener);
	parser.addErrorListener(&listener);
	auto *header = parser.header(); // 只能调一次：ANTLR 的 adaptivePredict 消费输入，二次调用返回空树
	if (!listener.message.empty()) throw std::runtime_error(listener.message);
	// 命名空间补全：短名声明会补上 ns 前缀
	std::string ns;
	if (header->namespaceDecl()) {
		const std::string raw = header->namespaceDecl()->getText();
		if (!raw.empty() && raw[0] == '#') ns = raw.substr(1);
		while (!ns.empty() && (ns.back() == ';' || ns.back() == '\n' || ns.back() == '\r')) ns.pop_back();
	}
	// 命名空间只做文档作用；匹配按声明原样（与宿主注册逻辑一致）。
	// 短名声明不补 ns —— 宿主的 when @get_message 注册的键就是 get_message。
	(void)ns;
	auto full = [](const std::string &n) { return n; };

	std::vector<HeaderDecl> out;
	// 文档注释归属：每个 DOC_LINE 块（起点相邻的行算一块）挂到其后第一条声明
	std::map<size_t, std::pair<std::string, std::map<std::string, std::string>>> docAtStart;
	{
		size_t lastDocStart = std::string::npos;
		std::string docSummary;
		std::map<std::string, std::string> docParams;
		for (auto *t : headerTokens.getTokens()) {
			if (t->getType() != SigilHeaderLexer::DOC_LINE) continue;
			const size_t start = (size_t)t->getStartIndex();
			// 与上一条 DOC_LINE 不相邻（中间隔了别的 token）→ 新文档块
			if (lastDocStart == std::string::npos || start > lastDocStart + t->getText().size() + 4) {
				docSummary.clear();
				docParams.clear();
			}
			parseDocLine(t->getText(), docSummary, docParams);
			docAtStart[start] = {docSummary, docParams};
			lastDocStart = start;
		}
	}
	auto docsBefore = [&](size_t declStart) {
		std::pair<std::string, std::map<std::string, std::string>> best;
		size_t bestStart = 0;
		for (auto &[docStart, docs] : docAtStart)
			if (docStart < declStart && docStart >= bestStart) { bestStart = docStart; best = docs; }
		return best;
	};
	for (auto *decl : header->declaration()) {
		HeaderDecl d;
		if (decl->triggerDecl()) {
			d.isTrigger = true;
			d.name = full(decl->triggerDecl()->qualifiedName()->getText());
			for (auto *p : decl->triggerDecl()->param()) d.params.push_back(p->IDENTIFIER()->getText());
		} else if (decl->exportDecl()) {
			d.name = full(decl->exportDecl()->qualifiedName()->getText());
			for (auto *p : decl->exportDecl()->param()) d.params.push_back(p->IDENTIFIER()->getText());
		} else continue;
		auto docs = docsBefore((size_t)decl->getStart()->getStartIndex());
		d.summary = docs.first;
		d.paramDocs = docs.second;
		out.push_back(d);
	}
	return out;
}

std::vector<HeaderDecl> loadHeadersFor(const Interp &interp, const std::string &source, const std::string &filename) {
	// 找出脚本里的 include 语句（词法层面：include '字符串';），读文件并解析
	std::vector<HeaderDecl> all;
	antlr4::ANTLRInputStream input(source);
	SigilLexer lexer(&input);
	antlr4::CommonTokenStream tokens(&lexer);
	tokens.fill();
	std::vector<std::string> files;
	for (size_t i = 0; i + 1 < tokens.getTokens().size(); i++) {
		if (tokens.getTokens()[i]->getType() != SigilLexer::KEY_INCLUDE) continue;
		// 下一个非 WS token 应是字符串字面量
		size_t j = i + 1;
		while (j < tokens.getTokens().size() && tokens.getTokens()[j]->getType() == SigilLexer::WS) j++;
		if (j >= tokens.getTokens().size()) continue;
		antlr4::Token *str = tokens.getTokens()[j];
		std::string text = str->getText();
		if (text.size() < 2) continue;
		text = text.substr(1, text.size() - 2);
		// 相对脚本目录解析；也试当前目录
		std::vector<std::string> candidates;
		if (!filename.empty()) {
			const auto pos = filename.find_last_of('/');
			if (pos != std::string::npos) candidates.push_back(filename.substr(0, pos + 1) + text);
		}
		candidates.push_back(text);
		for (const auto &path : candidates) {
			std::ifstream f(path);
			if (!f) continue;
			std::stringstream ss;
			ss << f.rdbuf();
			auto decls = parseHeader(ss.str(), path);
			all.insert(all.end(), decls.begin(), decls.end());
			break;
		}
	}
	return all;
}

static std::string jsonEscape(const std::string &raw) {
	std::string out;
	for (const char c : raw) {
		switch (c) {
		case '"': out += "\\\""; break;
		case '\\': out += "\\\\"; break;
		case '\n': out += "\\n"; break;
		case '\t': out += "\\t"; break;
		case '\r': break;
		default:
			if (static_cast<unsigned char>(c) < 0x20) { /* 控制字符丢弃 */ }
			else out += c;
		}
	}
	return out;
}

void printHeaderDocsJson(const std::vector<HeaderDecl> &decls) {
	std::cout << "[";
	for (size_t i = 0; i < decls.size(); i++) {
		if (i) std::cout << ",";
		const auto &d = decls[i];
		std::cout << "{\"name\":\"" << jsonEscape(d.name) << "\",\"isTrigger\":" << (d.isTrigger ? "true" : "false")
		          << ",\"params\":[";
		for (size_t k = 0; k < d.params.size(); k++) {
			if (k) std::cout << ",";
			std::cout << "\"" << jsonEscape(d.params[k]) << "\"";
		}
		std::cout << "],\"summary\":\"" << jsonEscape(d.summary) << "\",\"paramDocs\":{";
		bool first = true;
		for (const auto &[k, v] : d.paramDocs) {
			if (!first) std::cout << ",";
			first = false;
			std::cout << "\"" << jsonEscape(k) << "\":\"" << jsonEscape(v) << "\"";
		}
		std::cout << "}}";
	}
	std::cout << "]\n";
}

} // namespace sigil
