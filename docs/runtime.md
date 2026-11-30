# 运行时与对象模型（C++23）

实现分三层，全部在 `src/`：

```
grammar/*.g4 ──ANTLR──► src/parser/*（生成物）
                               │
                    runtime/interp.cpp（Visitor 求值）
                               │
                    runtime/values.cpp（对象模型）+ runtime/ops.cpp（运算符）
```

## 对象模型（参考 Python）

```
Value ──┬─ NullV / BoolV / NumV / StrV
        ├─ ListV / DictV
        ├─ FuncV（闭包 = 声明时的 Scope）/ NativeV
        ├─ ClassV（类属性 + 基类 + 方法表）
        └─ InstV（字段表）
```

- 值用 `std::shared_ptr<Value>` 传递，子类用 `dynamic_pointer_cast` 判断
- **`Object` 是内建根类**：`Interp::installObjectBase()` 里一次性注册全部 37 个魔法名的默认实现
  - 有实义的：`$str$` → `<类型名 实例>`、`$bool$` → true、`$eq$`/`$ne$` → 身份比较、`$hash$` → 地址、`$init$` → 空操作
  - 其余（`$add$` `$lt$` `$len$` `$getitem$` …）→ 抛 `类型 X 不支持 $名字$`
- 用户类、`enum`、`struct` 在创建时若没有基类，自动 `bases.push_back(Object)`，所以子类只覆盖需要的协议
- 方法体里直接写字段名（隐式 `self`）：查找时先作用域链，再落 `self` 的字段；赋值同理

## 求值

| 特性 | 实现 |
| --- | --- |
| 运行模式 | `hasMainEntry()` 扫顶层语句决定模式；main 模式走 `evalDeclarations()` + `callTrigger("main", argv)` |
| 作用域 | `Scope` 用 `shared_ptr` 连成链（闭包要比创建它的块活得久） |
| 块 | 新建子作用域，块值 = 末尾裸表达式 |
| 解构 | `let a, b = $[1, 2]` 按位置展开 |
| 运算符 | `ops.cpp` 先按文本查魔法名（`+`→`$add$`…），查不到再走内建 |
| 函数 | 默认值在**声明时**求值（Python 同款）；`*rest` 收位置，`**named` 收命名 |
| 类 | 类体里的 `let` 变成方法/类属性；`C(...)` 调 `$init$`（继承自 Object，默认空操作） |
| 控制流 | `break` / `continue` / `return` 用 C++ 异常；循环 `else` 只在没 `break` 时执行 |
| `throw` | 抛 `SigilThrow{V payload, ErrKind kind, string message}`，`catch (e)` 拿到 `{message, kind, value}` 字典 |
| `@导出` | 查 `Host::exports`，缺失 → `ErrKind::Host` |
| `when` | 注册到 `Host::triggers`（宿主侧事件循环再调） |
| `@quit()` | 解释器内置：`quit_ = true` 并抛 `QuitSignal`，`run()` 捕获后返回 null（不跑 `@main`） |
| `@main(args)` | **程序入口**（C++ `main` 的语义）：一旦顶层声明了 `when @main`，`run()` 不再顺序执行脚本——只执行顶层声明（let/const/fun/class/enum/struct/when），跳过普通语句，然后用运行参数列表调用 main，程序值 = 它的返回值 |

## 生命周期注意事项

语法树（`SigalCore`/`CommonTokenStream`/`SigilLexer`）必须比解释过程活得久——闭包和方法体里保存着
`ctx` 指针。因此 `Interp::run()` 把这些对象全部保存在解释器成员里（每次 run 追加一份），
**不要**用局部 parser 构造树后再让函数逃逸。

## 目录

```
runtime/values.hpp/.cpp   值模型（含 Object 协议钩子 strHook）
runtime/ops.cpp           运算符、下标、切片、内建
runtime/interp.hpp/.cpp   Visitor 解释器、作用域、调用、类、控制流
main.cpp                  命令行 + 演示宿主（print/log/reply/len/str）
```

## 宿主桥与并发（`--serve`）

```
sigil-cpp --serve bot.sig [--workers N] [--max-steps M]
```

启动与执行模型：

1. **启动：主线程扫描整个脚本，只做声明与触发器注册**（`let/const/fun/class/enum/struct/when`）。
   顶层普通语句（如裸 `@log('ready')`）**不执行**——脚本在 serve 模式下只负责"注册"。
2. **`@main` 在主线程执行**（若有），完成初始化后再进入事件循环。
3. **按 token 分道调度**：每个事件带一个 `token`（会话标识）。
   - **相同 token**：进入同一条队列，**严格顺序执行**（前一个跑完才跑下一个）
   - **不同 token**：各自起线程，**完全并发**（互不等待）
   - **没有 token**：视为独立事件，每个都单独起线程
   调度上不再有全局并发上限（`--workers` 保留但已不生效）。

通信：

- **入站（事件）**：stdin 每行 `{"event":"名字","token":"会话","args":[...]}`
- **入站（回包）**：`{"result":<id>,"value":<任意 JSON>}`，失败用 `{"result":<id>,"error":"说明"}`
- **出站**：脚本调用 `@导出` 时输出 `{"rpc":"名字","id":<自增>,"args":[...]}`，
  **然后阻塞等待**同名 id 的回包（超时 120 秒）——所以带返回值的导出（`@ai`、`@memory.get`、
  `@chat.summary`）和纯副作用导出（`@send`、`@memory.set`）用同一套协议，宿主都必须回包。

并发安全：

- 所有线程**共享同一个 Host（触发器表）与同一份全局作用域**，全局变量跨线程可见
- `Scope` 自带互斥，`lookup/assign/update` 内部加锁；复合赋值（`counter += 1`）走 `Scope::update`，
  读-改-写在同一把锁里完成，**不会丢失更新**
- 局部变量、函数调用栈、步数配额都是每线程独立（每线程一个 `Interp` 实例，共享 globals）
- 共享全局变量本身是并行的串行点：并发修改同一变量会限制加速比，
  纯局部计算的多事件在 4 并发下实测约 2.7× 加速
- 事件里 `@quit()` 会让整个进程正常退出 0；单事件超过 `--max-steps` 只终止该事件

## 已知限制

- `import` 还没接（返回 null）；除 `@main` 外其它 `when` 只登记，派发要宿主事件循环
- `break <标签>` 的标签匹配还没实现
- 步数上限 5e6（`--max-steps` 可调），没有墙钟超时
- 共享全局变量是并发的串行点：大量并发修改同一个变量会限制加速比（纯计算型脚本接近线性）
- 数值只有 double（`//` 与 `%` 已按数学语义处理）
