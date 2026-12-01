#include "runtime/interp.hpp"
#include "runtime/tokens.hpp"
#include "runtime/header.hpp"
#include "runtime/format.hpp"
#include "runtime/bridge.hpp"
#include <fstream>
#include <iostream>
#include <sstream>

using namespace sigil;

static V hostPrint(const std::vector<V> &args, const std::map<std::string, V> &) {
	for (size_t i = 0; i < args.size(); i++) {
		if (i) std::cout << ' ';
		std::cout << args[i]->str();
	}
	std::cout << std::endl;
	return vnull();
}
static V hostLog(const std::vector<V> &args, const std::map<std::string, V> &) {
	std::cout << "[log]";
	for (auto &a : args) std::cout << ' ' << a->str();
	std::cout << std::endl;
	return vnull();
}
static V hostReply(const std::vector<V> &args, const std::map<std::string, V> &) {
	std::cout << "[reply]";
	for (auto &a : args) std::cout << ' ' << a->str();
	std::cout << std::endl;
	return vnull();
}
static V hostLen(const std::vector<V> &args, const std::map<std::string, V> &) {
	return args.empty() ? vnum(0) : opLen(args[0]);
}
static V hostStr(const std::vector<V> &args, const std::map<std::string, V> &) {
	return vstr(args.empty() ? "" : args[0]->str());
}

int main(int argc, char **argv) {
	if (argc < 2) {
		std::cerr << "用法: sigil-cpp [--tokens|--format|--serve] <file.sig>" << std::endl;
		return 2;
	}
	// --header-docs <文件.sigh>：输出该头文件声明的 JSON（含 /// 文档注释），供编辑器 hover
	if (std::string(argv[1]) == "--header-docs") {
		if (argc < 3) { std::cerr << "用法: sigil-cpp --header-docs <文件.sigh>" << std::endl; return 2; }
		std::ifstream tf(argv[2]);
		if (!tf) { std::cerr << "读不了文件 " << argv[2] << std::endl; return 2; }
		std::stringstream ts;
		ts << tf.rdbuf();
		try {
			sigil::printHeaderDocsJson(sigil::parseHeader(ts.str(), argv[2]));
		} catch (const std::exception &e) {
			std::cerr << e.what() << std::endl;
			return 1;
		}
		return 0;
	}
	// --tokens-header：头文件语言（.sigh）的 token 流
	if (std::string(argv[1]) == "--tokens-header") {
		std::string src;
		if (argc >= 3) {
			std::ifstream tf(argv[2]);
			if (!tf) { std::cerr << "读不了文件 " << argv[2] << std::endl; return 2; }
			std::stringstream ts;
			ts << tf.rdbuf();
			src = ts.str();
		} else {
			std::stringstream ss;
			ss << std::cin.rdbuf();
			src = ss.str();
		}
		sigil::printHeaderTokens(src);
		return 0;
	}
	// --tokens：从 stdin 或文件读源码，输出高亮用 token 流（供编辑器语义高亮）
	if (std::string(argv[1]) == "--tokens") {
		std::string src;
		if (argc >= 3) {
			std::ifstream tf(argv[2]);
			if (!tf) { std::cerr << "读不了文件 " << argv[2] << std::endl; return 2; }
			std::stringstream ts;
			ts << tf.rdbuf();
			src = ts.str();
		} else {
			std::stringstream ss;
			ss << std::cin.rdbuf();
			src = ss.str();
		}
		sigil::printTokens(src);
		return 0;
	}
	// --serve <文件>：常驻宿主模式（@导出 走 stdout RPC，事件走 stdin）
	if (std::string(argv[1]) == "--serve" && argc >= 3) {
		int workers = 0; // 0 = 不限制并发（每个事件一个线程）
		long maxSteps = 0;
		for (int i = 3; i < argc; i++) {
			if (std::string(argv[i]) == "--workers" && i + 1 < argc) workers = std::atoi(argv[++i]);
			else if (std::string(argv[i]) == "--max-steps" && i + 1 < argc) maxSteps = std::atol(argv[++i]);
		}
		std::ifstream f(argv[2]);
		if (!f) { std::cerr << "读不了文件 " << argv[2] << std::endl; return 2; }
		std::stringstream ss;
		ss << f.rdbuf();
		auto host = std::make_shared<sigil::Host>();
		host->reg("print", [](const std::vector<V> &args, const std::map<std::string, V> &) {
			std::string line = "{\"log\":\"";
			for (size_t i = 0; i < args.size(); i++) line += (i ? " " : "") + args[i]->str();
			line += "\"}";
			std::cout << line << std::endl;
			return sigil::vnull();
		});
		sigil::Interp interp(host);
		if (maxSteps > 0) interp.setMaxSteps(maxSteps);
		return sigil::runServe(interp, host, ss.str(), argv[2], workers, maxSteps);
	}
	// --format [--indent N] [--tabs] [文件]：格式化（默认读 stdin）
	if (std::string(argv[1]) == "--format") {
		int indentWidth = 4;
		bool useTabs = false;
		std::string path;
		for (int i = 2; i < argc; i++) {
			const std::string a = argv[i];
			if (a == "--indent" && i + 1 < argc) indentWidth = std::atoi(argv[++i]);
			else if (a == "--tabs") useTabs = true;
			else path = a;
		}
		std::string src;
		if (!path.empty()) {
			std::ifstream f(path);
			if (!f) { std::cerr << "读不了文件 " << path << std::endl; return 2; }
			std::stringstream ss;
			ss << f.rdbuf();
			src = ss.str();
		} else {
			std::stringstream ss;
			ss << std::cin.rdbuf();
			src = ss.str();
		}
		std::cout << sigil::formatSource(src, indentWidth, useTabs);
		return 0;
	}
	std::ifstream in(argv[1]);
	if (!in) { std::cerr << "读不了文件 " << argv[1] << std::endl; return 2; }
	std::stringstream ss;
	ss << in.rdbuf();

	auto host = std::make_shared<Host>();
	host->reg("print", hostPrint);
	host->reg("log", hostLog);
	host->reg("reply", hostReply);
	host->reg("len", hostLen);
	host->reg("str", hostStr);

	std::vector<std::string> args;
	for (int i = 2; i < argc; i++) args.emplace_back(argv[i]);

	Interp it(host);
	try {
		V v = it.run(ss.str(), argv[1], args);
		if (it.quit()) return 0; // @quit() 正常退出
		std::cout << "// " << argv[1] << " => " << v->str() << std::endl;
	} catch (const SigilThrow &e) {
		std::cerr << "[错误] " << e.message << std::endl;
		return 1;
	}
	return 0;
}
