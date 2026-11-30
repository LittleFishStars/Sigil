#pragma once
#include <string>

namespace sigil {
/** 用词法 + 语法树重排版源码；indentWidth 为空格数，useTabs 为 true 时用制表符 */
std::string formatSource(const std::string &source, int indentWidth, bool useTabs);
} // namespace sigil
