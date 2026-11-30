// 代码格式化：用词法 + 语法树重排版（只有 block 才换行/缩进，括号与字面量保持紧凑）
#include "format.hpp"
#include "SigilCore.h"
#include "SigilCoreBaseVisitor.h"
#include "SigilLexer.h"
#include "antlr4-runtime.h"
#include <cstdio>
#include <set>
#include <string>
#include <vector>

namespace sigil {

namespace {

using Token = antlr4::Token;
using antlr4::tree::TerminalNode;

struct Structure : SigilCoreBaseVisitor {
	std::set<size_t> blockOpen, blockClose; // block 的 { }
	std::set<size_t> forSemi;               // for 里的两个 ;

	std::any visitBlock(SigilCore::BlockContext *c) override {
		if (!c->children.empty()) {
			if (auto *t = dynamic_cast<TerminalNode *>(c->children.front()))
				blockOpen.insert((size_t)t->getSymbol()->getTokenIndex());
			if (auto *t = dynamic_cast<TerminalNode *>(c->children.back()))
				blockClose.insert((size_t)t->getSymbol()->getTokenIndex());
		}
		return SigilCoreBaseVisitor::visitBlock(c);
	}
	std::any visitSwitchExpression(SigilCore::SwitchExpressionContext *c) override {
		for (size_t i = 0; i < c->children.size(); i++)
			if (auto *t = dynamic_cast<TerminalNode *>(c->children[i])) {
				const size_t idx = (size_t)t->getSymbol()->getTokenIndex();
				if (i == 0) continue;
				if (t->getSymbol()->getType() == SigilLexer::BRACE_LL) blockOpen.insert(idx);
				else if (t->getSymbol()->getType() == SigilLexer::BRACE_LR) blockClose.insert(idx);
			}
		return SigilCoreBaseVisitor::visitSwitchExpression(c);
	}
	std::any visitForExpression(SigilCore::ForExpressionContext *c) override {
		for (auto *t : c->SEMI()) forSemi.insert((size_t)t->getSymbol()->getTokenIndex());
		return SigilCoreBaseVisitor::visitForExpression(c);
	}
};

/** 码点下标 → UTF-8 字节偏移（ANTLR 的 token 下标是码点） */
std::vector<size_t> codePointBytes(const std::string &src) {
	std::vector<size_t> table;
	table.reserve(src.size() + 1);
	size_t i = 0;
	while (i < src.size()) {
		table.push_back(i);
		const unsigned char c = (unsigned char)src[i];
		size_t n = 1;
		if (c < 0x80) n = 1;
		else if ((c >> 5) == 0x6) n = 2;
		else if ((c >> 4) == 0xE) n = 3;
		else n = 4;
		i += n;
	}
	table.push_back(src.size());
	return table;
}

bool isWord(int type) {
	return type == SigilLexer::IDENTIFIER || type == SigilLexer::NUMBER ||
	       type == SigilLexer::STRING || type == SigilLexer::RAW_STRING ||
	       type == SigilLexer::FORMAT_STRING || type == SigilLexer::RAW_FORMAT_STRING ||
	       type == SigilLexer::BOOLEAN || type == SigilLexer::NULL_ ||
	       (type >= SigilLexer::MAGIC_ADD && type <= SigilLexer::MAGIC_INIT);
}

bool isKeyword(int type) { return type >= SigilLexer::KEY_LET && type <= SigilLexer::KEY_WHEN; }

/** 这些关键字后面紧跟的 ( 或 { 前面要留空格 */
bool wantsSpaceBefore(int type) {
	switch (type) {
	case SigilLexer::KEY_IF: case SigilLexer::KEY_WHILE: case SigilLexer::KEY_FOR:
	case SigilLexer::KEY_FOREACH: case SigilLexer::KEY_SWITCH: case SigilLexer::KEY_CATCH:
	case SigilLexer::KEY_FUN: case SigilLexer::KEY_CLASS: case SigilLexer::KEY_WHEN:
	case SigilLexer::KEY_ENUM: case SigilLexer::KEY_STRUCT: case SigilLexer::KEY_RETURN:
	case SigilLexer::KEY_THROW: case SigilLexer::KEY_INCLUDE: case SigilLexer::KEY_IMPORT:
		return true;
	default:
		return false;
	}
}

} // namespace

namespace {
struct ErrorCounter : antlr4::BaseErrorListener {
	int count = 0;
	void syntaxError(antlr4::Recognizer *, antlr4::Token *, size_t, size_t, const std::string &,
	                 antlr4::RecognitionException *) {
		count++;
	}
};
} // namespace

std::string formatSource(const std::string &source, int indentWidth, bool useTabs) {
	antlr4::ANTLRInputStream input(source);
	SigilLexer lexer(&input);
	ErrorCounter lexErr;
	lexer.removeErrorListeners();
	lexer.addErrorListener(&lexErr);
	antlr4::CommonTokenStream tokens(&lexer);
	SigilCore parser(&tokens);
	ErrorCounter parseErr;
	parser.removeErrorListeners();
	parser.addErrorListener(&parseErr);
	auto *program = parser.program();
	// 有语法错误就不动原文（格式化的前提是能正确解析）
	if (lexErr.count > 0 || parseErr.count > 0) return source;

	Structure st;
	st.visit(program);
	tokens.fill();


	const std::string unit = useTabs ? std::string("\t") : std::string((size_t)std::max(1, indentWidth), ' ');
	const std::vector<size_t> cpBytes = codePointBytes(source);
	auto byteOf = [&](size_t cp) { return cp < cpBytes.size() ? cpBytes[cp] : source.size(); };

	std::string out;
	out.reserve(source.size() + source.size() / 4);
	int indent = 0;
	bool inLabel = false;
	bool lineStart = true;
	bool pendingSpace = false;

	auto newline = [&]() {
		if (!lineStart) {
			out += '\n';
			lineStart = true;
		}
		pendingSpace = false;
	};
	auto write = [&](const std::string &s) {
		if (lineStart) {
			for (int i = 0; i < indent; i++) out += unit;
			lineStart = false;
		} else if (pendingSpace && !out.empty() && out.back() != ' ' && out.back() != '\n') {
			out += ' ';
		}
		out += s;
		pendingSpace = false;
	};

	const std::vector<antlr4::Token *> &all = tokens.getTokens();
	size_t lastStopCp = SIZE_MAX;
	auto prevTypeOf = [&](size_t i) -> int {
		while (i > 0) {
			i--;
			if (all[i]->getType() != SigilLexer::WS && all[i]->getType() != SigilLexer::DOC_WS) return (int)all[i]->getType();
		}
		return -1;
	};
	auto nextTypeOf = [&](size_t i) -> int {
		for (size_t j = i + 1; j < all.size(); j++)
			if (all[j]->getType() != SigilLexer::WS && all[j]->getType() != SigilLexer::DOC_WS) return (int)all[j]->getType();
		return (int)Token::EOF;
	};
	auto isDocModeToken = [](int type) {
		return type == SigilLexer::DOC_OPEN || type == SigilLexer::DOC_CLOSE ||
		       type == SigilLexer::DOC_TEXT || type == SigilLexer::DOC_EOL ||
		       type == SigilLexer::DOC_WS || type == SigilLexer::DOC_TAG_OTHER ||
		       (type >= SigilLexer::DOC_BRIEF && type <= SigilLexer::DOC_DEPRECATED);
	};
	auto isCommentType = [&](int type) {
		return type == SigilLexer::LINE_COMMENT || type == SigilLexer::BLOCK_COMMENT ||
		       type == SigilLexer::BLOCK_COMMENT_UNCLOSED || isDocModeToken(type);
	};
	for (size_t idx = 0; idx < all.size(); idx++) {
		antlr4::Token *t = all[idx];
		const int type = t->getType();
		if (type == Token::EOF) break;
		const std::string text = t->getText();
		if (text.empty()) continue;

		const size_t ti = (size_t)t->getTokenIndex();
		const size_t stopCpThis = (size_t)t->getStopIndex();


		// 注释：连续的注释 token 合并成一段（DOC_MODE 会把一个文档注释拆成多个 token）
		if (isCommentType(type)) {
			size_t stopCp = (size_t)t->getStopIndex();
			// 文档注释 '###' 是一个块：吸收后续 DOC_* 到 '###' 为止；行/块注释各自独立
			if (type == SigilLexer::DOC_OPEN) {
				size_t j = idx + 1;
				while (j < all.size()) {
					const int jt = all[j]->getType();
					if (jt == SigilLexer::WS || jt == SigilLexer::DOC_WS) { j++; continue; }
					if (!isDocModeToken(jt)) break;
					stopCp = (size_t)all[j]->getStopIndex();
					const bool closed = (jt == SigilLexer::DOC_CLOSE);
					j++;
					if (closed) break;
				}
				idx = j - 1;
			}
			// 从源码原样切片，保留注释内部的所有字符（含缩进与换行）
			const size_t b0 = byteOf((size_t)t->getStartIndex());
			const size_t b1 = byteOf(stopCp + 1);
			std::string block = source.substr(b0, b1 - b0);
			lastStopCp = stopCp;
			// 去掉首尾换行，避免多出空行（保证格式化幂等）
			while (!block.empty() && (block.back() == '\n' || block.back() == '\r')) block.pop_back();
			size_t from = 0;
			while (true) {
				const size_t nl = block.find('\n', from);
				const std::string part = block.substr(from, nl == std::string::npos ? std::string::npos : nl - from);
				if (!part.empty()) {
					write(part);
					newline();
				}
				if (nl == std::string::npos) break;
				from = nl + 1;
			}
			lastStopCp = stopCpThis;
			lastStopCp = stopCpThis;
		continue;
		}
		if (type == SigilLexer::WS || type == SigilLexer::DOC_WS) continue;

		// 原文里隔了空行的位置，输出一行空行（保持段落感）
		if (lineStart && lastStopCp != SIZE_MAX && t->getStartIndex() > (int)lastStopCp) {
			const size_t g0 = byteOf(lastStopCp + 1);
			const size_t g1 = byteOf((size_t)t->getStartIndex());
			int nl = 0;
			for (size_t k = g0; k < g1 && nl < 2; k++)
				if (source[k] == '\n') nl++;
			if (nl >= 2 && !out.empty() && out.back() == '\n') out += '\n';
		}

		if (st.blockOpen.count(ti)) {
			pendingSpace = true; // 块起始 { 前留空格：if x > 0 { / fun (x) {
			write("{");
			newline();
			indent++;
			lastStopCp = stopCpThis;
			lastStopCp = stopCpThis;
		continue;
		}
		if (st.blockClose.count(ti)) {
			indent = std::max(0, indent - 1);
			newline();
			write("}");
			// 后面是 ; 或 else/catch/finally 就留在同一行，否则换行
			const int nextType = nextTypeOf(idx);
			const bool glued = nextType == SigilLexer::SEMI || nextType == SigilLexer::COMMA ||
			                   nextType == SigilLexer::BRACE_SR || nextType == SigilLexer::BRACE_MR ||
			                   nextType == SigilLexer::BRACE_LR || nextType == Token::EOF;
			const bool spaced = nextType == SigilLexer::KEY_ELSE || nextType == SigilLexer::KEY_CATCH ||
			                    nextType == SigilLexer::KEY_FINALLY || nextType == SigilLexer::KEY_WHILE;
			if (glued) pendingSpace = false;        // };  })  },
			else if (spaced) pendingSpace = true;   // } else {
			else newline();
			lastStopCp = stopCpThis;
			lastStopCp = stopCpThis;
		continue;
		}
		if (type == SigilLexer::SEMI) {
			pendingSpace = false; // 分号紧贴前一个值
			if (st.forSemi.count(ti)) { // for 的分号不换行
				write(";");
				pendingSpace = true;
				lastStopCp = stopCpThis;
			lastStopCp = stopCpThis;
		continue;
			}
			write(";");
			newline();
			lastStopCp = stopCpThis;
			lastStopCp = stopCpThis;
		continue;
		}
		if (type == SigilLexer::COMMA) {
			write(",");
			pendingSpace = true;
			lastStopCp = stopCpThis;
			lastStopCp = stopCpThis;
		continue;
		}
		if (type == SigilLexer::BRACE_SL || type == SigilLexer::BRACE_ML) {
			// ( [ 紧跟前面的名字：if (x) / f(x) / a[0]
			const int prevType = prevTypeOf(idx);
			if (wantsSpaceBefore(prevType)) pendingSpace = true;
			write(type == SigilLexer::BRACE_SL ? "(" : "[");
			lastStopCp = stopCpThis;
			lastStopCp = stopCpThis;
		continue;
		}
		if (type == SigilLexer::BRACE_SR || type == SigilLexer::BRACE_MR) {
			write(type == SigilLexer::BRACE_SR ? ")" : "]");
			lastStopCp = stopCpThis;
			lastStopCp = stopCpThis;
		continue;
		}
		if (type == SigilLexer::BRACE_LL || type == SigilLexer::BRACE_LR) { // 字典/结构体字面量的花括号
			write(type == SigilLexer::BRACE_LL ? "{" : "}");
			lastStopCp = stopCpThis;
			lastStopCp = stopCpThis;
		continue;
		}
		if (type == SigilLexer::AT) { // @ 紧贴名字
			write("@");
			lastStopCp = stopCpThis;
			lastStopCp = stopCpThis;
		continue;
		}
		if (type == SigilLexer::DOLLAR) { // $[ ${ $( 紧贴
			write("$");
			lastStopCp = stopCpThis;
			lastStopCp = stopCpThis;
		continue;
		}
		if (type == SigilLexer::DOT) {
			write(".");
			lastStopCp = stopCpThis;
			lastStopCp = stopCpThis;
		continue;
		}
		if (type == SigilLexer::COLON) {
			pendingSpace = false;
			write(":");
			pendingSpace = true;
			lastStopCp = stopCpThis;
			lastStopCp = stopCpThis;
		continue;
		}
		// 层标签 <outer> / <1>：< 紧跟名字再跟 > 时整体紧凑
		if (text == "<") {
			size_t j = idx + 1;
			int seen = 0;
			int secondType = -1;
			while (j < all.size()) {
				const int jt = all[j]->getType();
				if (jt == SigilLexer::WS || jt == SigilLexer::DOC_WS) { j++; continue; }
				seen++;
				if (seen == 2) { secondType = jt; break; }
				j++;
			}
			if (secondType == SigilLexer::OP_LOG_GT) {
				write("<");
				inLabel = true;
				lastStopCp = stopCpThis;
				continue;
			}
		}
		if (inLabel && type == SigilLexer::OP_LOG_GT) {
			write(">");
			inLabel = false;
			pendingSpace = true; // <outer> for ...
			lastStopCp = stopCpThis;
			continue;
		}
		if (inLabel && (isWord(type) || isKeyword(type))) {
			write(text); // 标签内的名字紧贴尖括号
			lastStopCp = stopCpThis;
			continue;
		}
		if (text == "*" || text == "**") {
			// 形参的 *rest / **named：星号紧贴名字
			size_t j = idx + 1;
			while (j < all.size() && all[j]->getType() == SigilLexer::WS) j++;
			const int prevType = prevTypeOf(idx);
			const bool restParam = (j < all.size() && all[j]->getType() == SigilLexer::IDENTIFIER) &&
			                       (prevType == SigilLexer::BRACE_SL || prevType == SigilLexer::COMMA);
			if (restParam) {
				write(text);
				lastStopCp = stopCpThis;
			lastStopCp = stopCpThis;
		continue;
			}
		}
		if (type >= SigilLexer::OP_ADD && type <= SigilLexer::OP_ASSIGN_BIT_USR) {
			const bool tight = text == "++" || text == "--" || text == "!" || text == "~" ||
			                   text.find("ASSIGN") != std::string::npos;
			if (type >= SigilLexer::OP_ASSIGN && type <= SigilLexer::OP_ASSIGN_BIT_USR) {
				pendingSpace = true;
				write(text);
				pendingSpace = true;
			} else if (text == "++" || text == "--") {
				write(text);
			} else if (text == "!" || text == "~") {
				write(text);
			} else {
				pendingSpace = true;
				write(text);
				pendingSpace = true;
			}
			(void)tight;
			lastStopCp = stopCpThis;
			lastStopCp = stopCpThis;
		continue;
		}
		// 其他：关键字 / 标识符 / 字面量 / 魔法名
		if (isWord(type) || isKeyword(type)) {
			const int prevType = prevTypeOf(idx);
			if (isWord(prevType) || isKeyword(prevType) || prevType == SigilLexer::BRACE_SR ||
			    prevType == SigilLexer::BRACE_MR)
				pendingSpace = true;
			write(text);
			if (isKeyword(type)) pendingSpace = true;
			lastStopCp = stopCpThis;
			lastStopCp = stopCpThis;
		continue;
		}
		write(text);
	}

	// 收尾：去掉尾部空白行，保证以单个换行结束
	while (!out.empty() && (out.back() == '\n' || out.back() == ' ')) out.pop_back();
	out += '\n';
	return out;
}

} // namespace sigil
