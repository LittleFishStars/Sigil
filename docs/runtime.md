# 运行时与对象模型

解释器直接遍历 ANTLR 语法树（Visitor），不做独立 AST —— 省掉一层，语法改动后不需要再同步两套节点定义。

## 对象模型（参考 Python）

```
SigilValue ──┬─ NullValue / BoolValue / NumberValue / StringValue
             ├─ ListValue / TupleValue / DictValue
             ├─ FunctionValue（闭包 = 声明时的 Scope）/ BoundMethod / NativeFunction
             ├─ ClassValue（方法表 + 类属性 + 基类）
             └─ InstanceValue（字段表 + 类方法绑定）
```

- **一切都是对象**：值都是 `SigilValue` 的子类；`typeName` 就是语言里看到的类型名
- **方法绑定**：实例读属性时先查字段，再查类方法，找到 `FunctionValue` 就绑定成 `BoundMethod`
- **隐式 self**：方法体里直接写字段名（`x`）会先查局部/闭包，再落到 `self` 的字段上；
  赋值同理（`x = v` 写到实例字段）。显式写 `self.x` 也行
- **魔法名**：`$add$` / `$eq$` / `$str$` … 就是方法表里的普通条目，`ops.ts` 在运算符求值前先查它们

## 求值语义

| 特性 | 现在的实现 |
| --- | --- |
| 块 | 新建作用域，块的值 = 末尾**裸表达式**（带 `;` 的只是语句，块值 null） |
| `let` / `const` | 解构：`let a, b = $[1, 2]` 按位置展开；`const` 不可重新赋值 |
| 运算符 | 先查左操作数魔法名；`in` 查右操作数；其余走内建（数字/字符串/列表/元组/字典） |
| 赋值 | 支持 `a`、`a.b`、`a[k]`；复合赋值先读再算再写 |
| 函数 | 默认值在**声明时**求值（Python 同款）；命名实参按名字绑定；`*rest` 收位置，`**named` 收命名 |
| 类 | 类体里的 `let` 变成方法/类属性；`C(...)` 调 `$init$`（没有就一直报错，除非无参） |
| 枚举 / 结构体 | 枚举成员是类属性（可显式 `= 值`，否则自动递增）；结构体字面量按名字填字段 |
| 控制流 | `break` / `continue` / `return` 用内部异常；循环的 `else` 只在没有 `break` 时执行 |
| `throw` / `try` | 抛出的值包成 `SigilThrow`，`catch (e)` 拿到 `{message, kind, value}`（字典，支持 `e.message`） |
| `@导出` | 解析到宿主注册表；没有该名字 → `kind = "host"` 的错误 |
| `when @名字` | 注册到宿主触发器表，宿主 `fire` 时按位置绑定实参并执行块 |

## 目录

```
src/index.ts            对外 API：run / Interpreter / Host / createDemoHost
src/cli.ts              命令行入口
src/runtime/values.ts   对象模型
src/runtime/ops.ts      运算符与内建操作（含魔法名派发）
src/runtime/interpreter.ts  解释器
src/runtime/scope.ts    作用域链
src/runtime/host.ts     宿主接口（导出 + 触发器）
src/runtime/builtins.ts 演示宿主（print/log/reply/str/num/len）
src/parser/             生成物（npm run gen）
```

## 已知限制（都留了扩展点）

- `import 'x.sig'` 会用**同一个解释器**跑目标文件，作用域是全新的；还没有模块缓存/循环检测
- `include 'x.ohd'` 只记录文件名，头文件里的类型声明还没进入语义检查
- `break <名字>` / `continue <名字>` 的标签匹配还没实现（数字层级也没跳）
- 没有 `while`/`for` 的步数超时细分，只有整体 5e6 步上限
- 数值只有一种 double（`//` 与 `%` 已按数学语义处理，但没有 int/float 区分）
- 属性访问没有 `__getattr__` 之类的兜底协议，除魔法名外不支持动态属性
