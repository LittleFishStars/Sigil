# Sigil（符印语）

一门**面向嵌入**的脚本语言：所有表达式都有值、语法极小、与宿主只通过 `@名字` 对接。
语法用 ANTLR4 描述，解释器用 **C++23** 实现（单可执行文件，无运行时依赖，只链 `antlr4-runtime`）。

名字由来：这门语言最显眼的特征是各种前导符号——`$add$` 魔法名、`@名字` 对外接口、`<标签>` 层名、
`$[...]` `$ {...}` `$(...)` 字面量。这些符号在英文里就是 **sigil**（符印）。

## 特性

| 分类 | 内容 |
| --- | --- |
| 一切皆表达式 | `if` / `while` / `for` / `try` / `switch` / `let` / `fun` 都有值，都能参与运算（没有三元运算符，用 `if`） |
| 复合字面量 | 列表 `$[...]`、字典 `${k: v}`、元组 `$(...)`、键值对 `(k: v)` |
| 声明与类型 | `let` / `const`，可写类型注解 `let a: int`、`fun (x: int): str` |
| 函数 | 命名实参 `f(1, b: 2)`、默认值、两种不定长形参 `*rest` / `**named` |
| 面向对象 | `Object` 是内建根类（实现全部默认协议），用户类自动继承它；`enum` / `struct` 是匿名值 |
| 运算符重载 | 魔法名 `$add$` `$eq$` `$str$` … 共 37 个，固定名单（`grammar/SigilMagicLexer.g4`） |
| 类型判断 | `x is Number` / `v is Tuple` / `c is Class`，右侧用同一套类型名 |
| 宿主对接 | `@名字(参数…)` 调用外部能力；`when @名字(形参) { }` 注册触发器 |
| 默认外部能力 | `@quit()` 立即结束程序；`when @main(args)` 是**程序入口**（见下） |
| 错误处理 | `throw <expr>` / `try … catch (e) … finally` |
| 注释 | `#` 行注释、`## … ##` 块注释、`### … ###` 文档注释 |
| 多文件 | `import 'x.sig'`、`include 'x.sigh'`（头文件是独立小语言） |

## 目录

```
grammar/         ANTLR4 语法：装配头 + 词法分片 + 语法分片 + 独立头文件语言
src/         C++23 实现
  runtime/         值模型、运算符、作用域、解释器、宿主接口
  main.cpp         命令行入口
  CMakeLists.txt
tests/cases/     语义用例（.sig + 期望输出 .out）
scripts/gen.sh   生成解析器（默认 cpp，也可用 java 等目标自测语法）
scripts/test-cpp.sh  跑 tests/cases
docs/            syntax.md（语言规格）、runtime.md（实现说明）、embedding.md（嵌入指南）
editors/vscode/  VS Code 插件：语法高亮 + 补全（用法见该目录 README）
examples/        hello.sig（能力总览）、fib.sig（斐波那契）、qq.sigh
```

## 快速开始

```bash
# 1) 生成 C++ 解析器到 src/parser
scripts/gen.sh cpp src/parser

# 2) 构建（需要 antlr4-runtime + cmake + 支持 C++23 的编译器）
cmake -S src -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8

# 3) 运行（脚本名之后是运行参数，传给 when @main(args)）
./build/sigil-cpp examples/hello.sig
./build/sigil-cpp examples/hello.sig alpha beta

# 4) 测试
scripts/test-cpp.sh
```

## 两种运行模式

| 脚本里有 `when @main` | 行为 |
| --- | --- |
| 有 | **不按顺序执行**（等价于 C++ 的 `main`）：只执行顶层**声明**（`let`/`const`/`fun`/`class`/`enum`/`struct`/`when`），跳过普通语句，然后以 `@main` 为入口，`args` 是运行参数列表，程序值 = `main` 的返回值 |
| 无 | 按顺序执行顶层语句，程序值 = 末尾裸表达式 |

```
when @main(args) { @print('entry, args=' + args); 7 };

@print('这行不会执行');      # main 模式下普通语句被跳过
let helper = fun (x) { x * 2 };   # 声明照常执行，main 里可以直接用
```

```bash
./build/sigil-cpp app.sig alpha beta   # → entry, args=["alpha", "beta"]
```

## 对象模型

`Object` 是内建根类，**实现全部 37 个魔法名的默认行为**：`$str$` 给 `<类型名 实例>`、`$bool$` 恒真、
`$eq$` 比身份、`$hash$` 取地址，`$init$` 空操作，其余运算符一律抛「不支持」。用户类、`enum`、`struct`
都自动继承 `Object`，所以子类只需要覆盖用到的那几个协议：

```
let Vec = class (Object) {
    let $init$ = fun (v) { x = v };
    let $add$ = fun (o) { Vec(x + o.x) };
    let $str$ = fun () { 'Vec(' + x + ')' };
};
```

详见 [docs/runtime.md](docs/runtime.md)。

## 状态

- ✅ 语法层：词法/语法/头文件语言三份 grammar，生成零告警
- ✅ 解释器：值与对象模型、作用域与闭包、运算符与魔法名、控制流、异常、宿主导出、触发器
- ⬜ 语言服务器（`@` 注册与触发 → 进程外宿主）、模块缓存、头文件类型检查、REPL
