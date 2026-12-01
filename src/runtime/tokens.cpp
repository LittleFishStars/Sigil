#include "tokens.hpp"
// 头文件语言 token 流（SigilHeader 独立语法）。
// values.hpp 为 boost 定义了宏 EOF；生成 parser 头里有 EOF() 方法，先解掉再包含，然后恢复。
#undef EOF
#include "SigilHeaderLexer.h"
#include "SigilHeaderParser.h"
#include "SigilCore.h"
#include "SigilCoreBaseVisitor.h"
#include "SigilLexer.h"
#include "antlr4-runtime.h"

// 本 TU 不用 boost，不需要恢复 EOF 宏
#include <set>
#include <unordered_map>

namespace sigil {

namespace {

using Token = antlr4::Token;

/* 语法上下文标注：把「名字」按它在语法树里的角色分类 */
struct NameKinds : SigilCoreBaseVisitor {
	std::unordered_map<size_t, std::string> byIndex; // token index → 类别

	void mark(Token *t, const char *kind) {
		if (t) byIndex[(size_t)t->getTokenIndex()] = kind;
	}

	std::any visitExportExpression(SigilCore::ExportExpressionContext *c) override {
		for (auto *id : c->exportName()->IDENTIFIER()) mark(id->getSymbol(), "export");
		return SigilCoreBaseVisitor::visitExportExpression(c);
	}
	std::any visitTriggerExpression(SigilCore::TriggerExpressionContext *c) override {
		for (auto *id : c->exportName()->IDENTIFIER()) mark(id->getSymbol(), "export");
		return SigilCoreBaseVisitor::visitTriggerExpression(c);
	}
	std::any visitTypeRef(SigilCore::TypeRefContext *c) override {
		for (size_t i = 0; i < c->children.size(); i++)
			if (auto *tn = dynamic_cast<antlr4::tree::TerminalNode *>(c->children[i]))
				if (tn->getSymbol()->getType() == SigilLexer::IDENTIFIER) mark(tn->getSymbol(), "type");
		return SigilCoreBaseVisitor::visitTypeRef(c);
	}
	std::any visitCallExpression(SigilCore::CallExpressionContext *c) override {
		mark(c->IDENTIFIER()->getSymbol(), "function");
		return SigilCoreBaseVisitor::visitCallExpression(c);
	}
	std::any visitInvoke(SigilCore::InvokeContext *c) override {
		if (auto *nm = c->name())
			if (auto *id = nm->IDENTIFIER()) mark(id->getSymbol(), "property");
		return SigilCoreBaseVisitor::visitInvoke(c);
	}
};

bool inSet(int type, std::initializer_list<int> types) {
	for (int t : types) if (t == type) return true;
	return false;
}

/** UTF-8 源码里「码点索引 → 字节偏移」表（ANTLR 的 getStartIndex 是码点下标） */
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

/** 输出一段区间；跨行（多行注释）按行拆成多条，编辑器侧只需处理单行 */
void emitSpan(size_t startByte, const std::string &text, const char *kind) {
	size_t lineStart = 0;
	for (size_t i = 0; i <= text.size(); i++) {
		if (i == text.size() || text[i] == '\n') {
			if (i > lineStart) std::printf("%zu %zu %s\n", startByte + lineStart, i - lineStart, kind);
			lineStart = i + 1;
		}
	}
}

std::string kindOfToken(int type, const NameKinds &kinds, const Token *tok) {
	if (inSet(type, {SigilLexer::LINE_COMMENT, SigilLexer::BLOCK_COMMENT,
	                 SigilLexer::BLOCK_COMMENT_UNCLOSED, SigilLexer::DOC_OPEN,
	                 SigilLexer::DOC_CLOSE, SigilLexer::DOC_TEXT}))
		return "comment";
	if (inSet(type, {SigilLexer::DOC_BRIEF, SigilLexer::DOC_PARAM, SigilLexer::DOC_RETURN,
	                 SigilLexer::DOC_THROWS, SigilLexer::DOC_EXAMPLE, SigilLexer::DOC_NOTE,
	                 SigilLexer::DOC_SEE, SigilLexer::DOC_AUTHOR, SigilLexer::DOC_SINCE,
	                 SigilLexer::DOC_TODO, SigilLexer::DOC_TYPE, SigilLexer::DOC_DEPRECATED}))
		return "doctag";
	if (type == SigilLexer::NUMBER) return "number";
	if (inSet(type, {SigilLexer::STRING, SigilLexer::RAW_STRING, SigilLexer::STRING_UNCLOSED}))
		return "string";
	if (type == SigilLexer::BOOLEAN) return "keyword";
	if (type == SigilLexer::NULL_) return "keyword";
	if (type == SigilLexer::IDENTIFIER) {
		auto it = kinds.byIndex.find((size_t)tok->getTokenIndex());
		return it == kinds.byIndex.end() ? "variable" : it->second;
	}
	if (type == SigilLexer::WS) return "";
	// 魔法名、关键字、运算符、标点在枚举里都是连续区间
	if (type >= SigilLexer::MAGIC_ADD && type <= SigilLexer::MAGIC_INIT) return "magic";
	if (type >= SigilLexer::KEY_LET && type <= SigilLexer::KEY_WHEN) return "keyword";
	if (type >= SigilLexer::OP_ADD && type <= SigilLexer::OP_ASSIGN_BIT_USR) return "operator";
	if (type >= SigilLexer::BRACE_SL && type <= SigilLexer::ARROW) return "punctuation";
	return "";
}

/* f-string：拆成字符串片段 + 插值内部（内部再做一次词法） */
void emitFString(size_t startByte, const std::string &text,
                 std::initializer_list<int> innerTypes) {
	const std::string prefix = text.substr(0, text.size() > 0 && (text[0] == 'r' || text[0] == 'f') ? 2 : 0);
	size_t q = 0;
	while (q < text.size() && (text[q] == 'r' || text[q] == 'f')) q++;
	if (q >= text.size()) { std::printf("%zu %zu string\n", startByte, text.size()); return; }
	const char quote = text[q];
	size_t bodyStart = q + 1;
	size_t bodyEnd = text.size();
	if (bodyEnd > bodyStart && text[bodyEnd - 1] == quote) bodyEnd--;
	const size_t bodyByte = startByte + bodyStart;

	std::printf("%zu %zu string\n", startByte, bodyStart); // 前缀 + 开引号
	size_t segStart = 0;
	auto flushSegment = [&](size_t from, size_t to) {
		if (to > from) std::printf("%zu %zu string\n", bodyByte + from, to - from);
	};
	size_t i = 0;
	const std::string body = text.substr(bodyStart, bodyEnd - bodyStart);
	while (i < body.size()) {
		if (body[i] == '{' && i + 1 < body.size() && body[i + 1] == '{') { i += 2; continue; }
		if (body[i] == '}' && i + 1 < body.size() && body[i + 1] == '}') { i += 2; continue; }
		if (body[i] == '{') {
			flushSegment(segStart, i);
			// 插值可能嵌套（{if c { f"..." }}）：要匹配到与 { 配对的 }，
			// 跳过内层 f-string 的 {} 与字符串里的 {}，否则 find('}') 会提前截断，
			// 内层词法对残缺文本跑出的 token 全部错位
			size_t close = std::string::npos;
			{
				int depth = 0;
				size_t k = i;
				while (k < body.size()) {
					if (body[k] == 'f' || body[k] == 'r') {
						// 可能是内层 f-string / r-string：跳过其引号体
						size_t m = k;
						while (m < body.size() && (body[m] == 'f' || body[m] == 'r')) m++;
						if (m < body.size() && (body[m] == '"' || body[m] == '`' || body[m] == '\'')) {
							const char innerQuote = body[m];
							size_t e = m + 1;
							while (e < body.size()) {
								if (body[e] == '\\') { e += 2; continue; }
								if (body[e] == innerQuote) break;
								e++;
							}
							k = e + 1;
							continue;
						}
					}
					if (body[k] == '{') depth++;
					else if (body[k] == '}') {
						depth--;
						if (depth == 0) { close = k; break; }
					}
					k++;
				}
			}
			if (close == std::string::npos) { i++; continue; }
			std::printf("%zu %zu punctuation\n", bodyByte + i, 1);
			const std::string inner = body.substr(i + 1, close - i - 1);
			const std::vector<size_t> innerBytes = codePointBytes(inner);
			// 插值内部：再跑一次词法
			antlr4::ANTLRInputStream in(inner);
			SigilLexer lx(&in);
			lx.removeErrorListeners();
			antlr4::CommonTokenStream ts(&lx);
			ts.fill();
			for (auto *t : ts.getTokens()) {
				if (t->getType() == Token::EOF) break;
				const int tt = t->getType();
				std::string k;
				if (tt == SigilLexer::NUMBER) k = "number";
				else if (tt == SigilLexer::IDENTIFIER) k = "variable";
				else if (tt >= SigilLexer::KEY_LET && tt <= SigilLexer::KEY_WHEN) k = "keyword";
				else if (tt >= SigilLexer::OP_ADD && tt <= SigilLexer::OP_ASSIGN_BIT_USR) k = "operator";
				else if (tt == SigilLexer::WS) k = "";
				else k = "punctuation";
				const size_t innerOff = (size_t)t->getStartIndex();
				const size_t byteOff = innerOff < innerBytes.size() ? innerBytes[innerOff] : inner.size();
				if (tt == SigilLexer::FORMAT_STRING || tt == SigilLexer::RAW_FORMAT_STRING) {
					// 内层又是 f-string：递归展开（含它自己的插值），base 对齐到 inner 的文件位置
					emitFString(bodyByte + i + 1 + byteOff, t->getText(), {});
					continue;
				}
				if (!k.empty())
					std::printf("%zu %zu %s\n", bodyByte + i + 1 + byteOff, t->getText().size(), k.c_str());
			}
			std::printf("%zu %zu punctuation\n", bodyByte + close, 1);
			i = close + 1;
			segStart = i;
			continue;
		}
		i++;
	}
	flushSegment(segStart, body.size());
	if (bodyEnd < text.size()) std::printf("%zu 1 string\n", startByte + bodyEnd); // 闭引号
}

} // namespace

void printTokens(const std::string &source) {
	antlr4::ANTLRInputStream input(source);
	SigilLexer lexer(&input);
	lexer.removeErrorListeners();
	antlr4::CommonTokenStream tokens(&lexer);
	SigilCore parser(&tokens);
	parser.removeErrorListeners();
	auto *program = parser.program();

	NameKinds kinds;
	kinds.visit(program);

	tokens.fill();
	const std::vector<size_t> cpBytes = codePointBytes(source);
	size_t prevEnd = 0; // 保证输出单调不重叠：文档注释里 DOC_TEXT 与 DOC_TAG 会相互覆盖
	for (auto *t : tokens.getTokens()) {
		if (t->getType() == Token::EOF) break;
		const int type = t->getType();
		// ANTLR 的 startIndex 是码点下标，转成 UTF-8 字节偏移
		const size_t cpIdx = (size_t)t->getStartIndex();
		const size_t start = cpIdx < cpBytes.size() ? cpBytes[cpIdx] : source.size();
		const size_t len = t->getText().size();
		if (start < prevEnd) continue;
		if (inSet(type, {SigilLexer::FORMAT_STRING, SigilLexer::RAW_FORMAT_STRING})) {
			emitFString(start, t->getText(), {});
			prevEnd = start + len;
			continue;
		}
		const std::string kind = kindOfToken(type, kinds, t);
		if (kind.empty()) continue;
		emitSpan(start, t->getText(), kind.c_str());
		prevEnd = start + len;
	}
}

void printHeaderTokens(const std::string &source) {
	antlr4::ANTLRInputStream input(source);
	SigilHeaderLexer lexer(&input);
	lexer.removeErrorListeners();
	antlr4::CommonTokenStream tokens(&lexer);
	tokens.fill();
	const std::vector<size_t> cpBytes = codePointBytes(source);
	size_t prevEnd = 0;
	auto out = [&](size_t start, size_t len, const char *kind) {
		if (start < prevEnd) return;
		std::printf("%zu %zu %s\n", start, len, kind);
		prevEnd = start + len;
	};
	// 命名空间行的特殊高亮：# 开头整行归 namespace
	for (auto *t : tokens.getTokens()) {
		if (t->getType() == Token::EOF) break;
		const int type = t->getType();
		const size_t cpIdx = (size_t)t->getStartIndex();
		const size_t start = cpIdx < cpBytes.size() ? cpBytes[cpIdx] : source.size();
		const size_t len = t->getText().size();
		switch (type) {
		case SigilHeaderLexer::LINE_COMMENT:
		case SigilHeaderLexer::BLOCK_COMMENT:
		case SigilHeaderLexer::DOC_COMMENT:
			out(start, len, "comment");
			break;
		case SigilHeaderLexer::NS: {
			// NS 规则把行尾的 \n（或 ;）也吃进 token，先剥掉再发，
			// 否则名字长度跨行，插件端按跨行截断只给第一个字符上色
			std::string nsText = t->getText();
			while (!nsText.empty() && (nsText.back() == '\n' || nsText.back() == '\r' || nsText.back() == ';'))
				nsText.pop_back();
			if (nsText.size() >= 1) out(start, 1, "punctuation");
			if (nsText.size() >= 2) out(start + 1, nsText.size() - 1, "function");
			break;
		}
		case SigilHeaderLexer::IDENTIFIER: {
			// 上下文判定：前一个非隐藏 token 是 '~' 或 '@' → 名字；':' 后 → 类型；否则参数名
			// （隐藏通道里注释已剔除，直接看 token 序）
			const auto &all = tokens.getTokens();
			// 找本 token 在流里的位置
			size_t idx = 0;
			for (size_t k = 0; k < all.size(); k++)
				if (all[k] == t) { idx = k; break; }
			// 向前找最近的可见 token
			int prevType = 0;
			for (ssize_t k = (ssize_t)idx - 1; k >= 0; k--) {
				const int ty = all[k]->getType();
				if (ty == SigilHeaderLexer::WS) continue;
				prevType = ty;
				break;
			}
			// 隐式 token 编号（grammar 首次出现顺序）：
			// T__0='@' T__1='(' T__2=',' T__3=')' T__4='->' T__5=';' T__6='~' T__7=':'
			if (prevType == SigilHeaderLexer::T__0 || prevType == SigilHeaderLexer::T__6) {
				// '@' 或 '~' 后的名字 = 导出/触发器名
				out(start, len, "function");
			} else if (prevType == SigilHeaderLexer::T__7) {
				// ':' 后的类型
				out(start, len, "type");
			} else {
				out(start, len, "variable");
			}
			break;
		}
		default: {
			// 标点与关键字：~ @ ( ) : , ; -> #
			const std::string text = t->getText();
			if (text == "->" || type == SigilHeaderLexer::T__4) out(start, len, "operator");
			else out(start, len, "punctuation");
			break;
		}
		}
	}
}

} // namespace sigil
