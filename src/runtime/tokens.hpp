// 语义高亮 token 流：供编辑器插件消费
#pragma once
#include <string>

namespace sigil {
/** 主语言 token 流（byte offset | byte length | kind），供 `--tokens` */
void printTokens(const std::string &source);
/** 头文件语言 token 流，供 `--tokens-header` */
void printHeaderTokens(const std::string &source);
} // namespace sigil
