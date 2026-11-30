// 宿主桥：把 Sigil 当成常驻子进程跑，@导出 走 stdout RPC，宿主事件走 stdin
#pragma once
#include "interp.hpp"
#include <string>

namespace sigil {
/** 值 → 单行 JSON */
std::string toJson(const V &v);

/** 跑脚本并进入事件循环（stdin 每行一个 {"event":"名字","args":[...]}） */
/** maxConcurrency：<=0 表示不限（每个事件直接起线程）；>0 时作为并发上限 */
int runServe(Interp &interp, const std::shared_ptr<Host> &host, const std::string &source,
             const std::string &filename, int maxConcurrency = 0, long maxSteps = 0);
} // namespace sigil
