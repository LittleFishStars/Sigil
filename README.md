# Sigil（符印语）

一门**面向嵌入**的脚本语言：所有表达式都有值、语法极小、与宿主只通过 `@名字` 对接。
ANTLR4 语法，可生成任意 ANTLR 目标语言（TypeScript / Java / Python / Go / Rust …），
解析器本身不依赖任何宿主环境，因此可以嵌进 bot、编辑器、构建脚本、插件系统等任何需要脚本的地方。

名字由来：这门语言最显眼的特征是各种前导符号——`$add$` 魔法名、`@名字` 对外接口、`<标签>` 层名、
`$[...]` `$ {...}` `$(...)` 字面量。这些符号在英文里就是 **sigil**（符印）。

## 特性

| 分类 | 内容 |
| --- | --- |
| 一切皆表达式 | `if` / `while` / `for` / `try` / `switch` / `let` / `fun` 都有值，都能参与运算（没有三元运算符，用 `if`） |
| 复合字面量 | 列表 `$[...]`、字典 `${k: v}`、元组 `$(...)`、键值对 `(k: v)` |
| 声明与类型 | `let` / `const`，可写类型注解 `let a: int`、`fun (x: int): str` |
| 函数 | 命名实参 `f(1, b: 2)`、默认值、两种不定长形参 `*rest` / `**named` |
| 面向对象 | `class (A): B { }`；`enum` / `struct` 是匿名值，用 `let` 绑定 |
| 运算符重载 | 魔法名 `$add$` `$eq$` `$str$` … 共 37 个，固定名单（`grammar/SigilMagicLexer.g4`） |
| 宿主对接 | `@名字(参数…)` 调用外部能力；`when @名字(形参) { }` 注册触发器 |
| 错误处理 | `throw <expr>` / `try … catch (e) … finally` |
| 注释 | `#` 行注释、`## … ##` 块注释、`### … ###` 文档注释（`:brief` 等 tag 独立成 token） |
| 多文件 | `import 'x.sig'`（表达式，返回被导入文件末尾表达式的值）、`include 'x.ohd'`（引入头文件） |
| 头文件 | 一门独立的小语言（`grammar/SigilHeader.g4`），给自己和外部工具看的类型契约 |

## 目录

```
grammar/    ANTLR4 语法：1 个装配头 + 6 个词法分片 + 5 个语法分片 + 1 个独立头文件语言
docs/       syntax.md（语言规格）、embedding.md（怎么嵌进宿主）
examples/   hello.sig、qq.ohd（可解析的样例）
scripts/    gen.sh（生成解析器）
tools/      ParseMain.java（生成 Java 目标后的冒烟测试）
```

## 快速开始

```bash
npm install                 # antlr4 运行时 + typescript
npm run build               # 生成解析器（src/parser）并编译到 dist
npm test                    # 12 组语义测试
node dist/cli.js examples/hello.sig
```

## 快速开始（只跑语法）

```bash
# 生成解析器（默认 TypeScript，输出到 gen/typescript/）
scripts/gen.sh
# 生成 Java 目标（工具链自测用，输出到 gen/java/）
scripts/gen.sh java

# 冒烟测试：用生成的 Java 解析器解析样例
scripts/gen.sh java
javac -cp "$(scripts/gen.sh --print-jar)" -d gen/java gen/java/*.java tools/ParseMain.java
java -cp "$(scripts/gen.sh --print-jar):gen/java" ParseMain examples/hello.sig
```

ANTLR jar 会缓存在 `~/.local/share/antlr/`，只在缺的时候下载。

## 嵌入（最小 API 形状）

解析器只负责**认形状**，语义全在运行时；建议的运行时接口：

```ts
import { parse } from 'sigil-lang';                 // 包内提供，封装 ANTLR 生成物
const program = parse(source);                      // → 语法树

const vm = createInterpreter({
  exports: { qq: { send: (a) => ..., } },           // @qq.send(...) 解析到这里
  triggers: { message: (args) => ... },             // when @message(...) 注册到这里
  magic: { add: (a, b) => ... },                    // $add$ 协议，可选覆盖默认
});
vm.run(program, { scope: {} });
```

约定：
- 宿主能力一律通过 `@名字` 动态注册，语法层不认识任何具体接口名——所以同一个语言能塞进任何宿主
- `when @名字` 由宿主触发时调用，参数按位置绑定
- 魔法名固定 37 个，名单外写不出来（语法错误），不存在「运行时才发现不支持」

详见 [docs/embedding.md](docs/embedding.md)。

## 文档

- [docs/syntax.md](docs/syntax.md) —— 完整语言规格（语法、约束、已实测样例、坑）
- [docs/embedding.md](docs/embedding.md) —— 嵌入宿主的设计约定与实现路线

## 状态

- ✅ 语法层完整：词法/语法/头文件语言三份 grammar，生成零告警，样例与回归全通过
- ⬜ 实现层：AST 构建、解释器、语言服务器（`@` 注册与触发）、与各宿主对接
- ⬜ 打包发布：npm 包、CI、版本策略

## 许可

待定（原作者项目 OpenQQ 为 AGPL-3.0；独立后再决定是沿用还是改用 MIT）。
