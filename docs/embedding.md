# 嵌入指南

Sigil 的设计目标是「语法与宿主彻底解耦」：语法层不认识任何具体接口，宿主能力一律通过 `@名字` 注入。

## 宿主接口

C++ 侧只需要实现一个 `Host`：

```cpp
auto host = std::make_shared<sigil::Host>();
host->reg("print", [](const std::vector<V> &args, const std::map<std::string, V> &) {
    for (auto &a : args) std::cout << a->str() << " ";
    std::cout << std::endl;
    return sigil::vnull();
});
host->reg("qq.send", [](const std::vector<V> &args, const std::map<std::string, V> &named) {
    // 位置实参在 args，命名实参在 named
    return sigil::vbool(true);
});

sigil::Interp vm(host);
V result = vm.run(source, "script.sig");   // 程序值 = 末尾裸表达式
```

- 名字是**点分**的：`@qq.send(...)` → `reg("qq.send", ...)`
- 缺失的名字抛 `ErrKind::Host`，可以被脚本里的 `try/catch` 捕获
- **解释器自带两个默认外部能力**：`@quit()`（结束当前 run，`interp.quit()` 可查）与
  `when @main(args)`（程序入口：声明了它就只跑声明再跑 main，`args` 为 `Interp::run` 的运行参数）。
  宿主若自行注册同名 `quit`，以宿主的实现为准
- `Interp::run(source, filename, args)` 的第三个参数就是运行参数；`run()` 返回后可用
  `interp.quit()` 判断是否被 `@quit()` 提前结束
- `when @message(from, text) { ... }` 会登记到 `host->triggers["message"]`，由宿主事件循环调用

## 生命周期

`Interp::run()` 会持有该次解析的 lexer/parser/语法树，闭包捕获的 `ctx` 因此始终有效。
一个 `Interp` 可以连续 `run` 多个文件（作用域是全局链，`import` 将来走同一实例）。

## 建议的边界

| 能力 | 谁负责 |
| --- | --- |
| 语法、对象模型、控制流、异常 | 语言（`src-cpp`） |
| `@导出` 的具体实现、事件派发、超时/步数策略 | 宿主 |
| 错误呈现（日志/回消息） | 宿主（读 `SigilThrow::kind`） |
| 资源限制 | 宿主包一层：总步数已有 `maxSteps_`，其余靠宿主兜底 |

## 构建集成

```bash
scripts/gen.sh cpp src-cpp/parser     # 生成解析器（需要 ANTLR jar，缓存于 ~/.local/share/antlr）
cmake -S src-cpp -B build-cpp -DCMAKE_BUILD_TYPE=Release
cmake --build build-cpp -j8
```

产物是单个可执行文件 `build-cpp/sigil-cpp`，只依赖 `libantlr4-runtime`。
