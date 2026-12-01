// 头文件（.sigh）解析：登记导出与触发器声明
// 语法见 grammar/SigilHeader.g4：
//   #命名空间
//   @导出(参数: 类型, ...) -> 返回类型;
//   ~@触发器(参数: 类型, ...);        ← 声明宿主会投递的事件
#pragma once
#include "interp.hpp"
#include <string>
#include <vector>

namespace sigil {

struct HeaderDecl {
	std::string name;                    // 完整名（含命名空间前缀时为 ns.name）
	std::vector<std::string> params;     // 参数名列表
	bool isTrigger = false;              // true = ~@ 触发器声明
	std::string summary;                 // /// 文档注释的总说明
	std::map<std::string, std::string> paramDocs; // 参数名 → 解释（:name text）
};

/** 解析 .sigh 内容；语法错误抛 std::runtime_error（带行列号） */
std::vector<HeaderDecl> parseHeader(const std::string &source, const std::string &filename);

/** 把声明列表输出为 JSON（给编辑器 hover/补全）：[{name,isTrigger,params,summary,paramDocs}] */
void printHeaderDocsJson(const std::vector<HeaderDecl> &decls);

/** 按 include 语句读入并解析头文件；返回全部声明（脚本里每个 include 一次） */
std::vector<HeaderDecl> loadHeadersFor(const Interp &interp, const std::string &source, const std::string &filename);

} // namespace sigil
