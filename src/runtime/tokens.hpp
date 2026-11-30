// 高亮用的 token 流：用真正的词法 + 语法分析产出，供编辑器 semantic tokens 使用
#pragma once
#include <string>

namespace sigil {
/** 输出 "字节偏移 字节长度 类别" 每行一条；类别见 tokens.cpp */
void printTokens(const std::string &source);
} // namespace sigil
