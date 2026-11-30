# Sigil 语言规格

Sigil（符印语）的完整语法规格。语言最初是给 OpenQQ 的 Bot 做「积木编程的文本对等物」，
但语法层与宿主完全解耦，任何需要脚本的地方都能嵌（见 [embedding.md](embedding.md)）。

## 现状

以 TIE 的 ANTLR 语法（`/home/ylxc/Projects/study/ANTLR/TIE/Antlr`）为起点，已做的改动：

1. `TIE` 前缀统一改名（`TIE` → `OQL` → 现名 `Sigil`；文件名、`grammar` 声明、`import` 全部同步），
   按仓库 `.gitattributes` 统一成 LF；
2. 删除 `NEWLINE` token，**换行不再是语句分隔符**，语句只靠 `;` 分隔；
3. 新增 `for`（三段式）与 `foreach`（`in` 迭代）两种循环；
4. 修掉「关键字被 `IDENTIFIER` 吃掉」的既有缺陷（做法见下文「已修复的问题」）；
5. 四种循环（`while` / `do-while` / `for` / `foreach`）都支持 Python 风格的 `else` 分支；
6. 新增 `break` / `continue`，循环 `else` 的「被 break 跳过」语义至此才成立；
7. 对外接口：`@名字(参数...)` 导出表达式，主体/外部两层设计，名字由外部程序在运行时注册
   （原先写死的 21 个导出名 token 已删除，规则并入 parser 分片的 `SigilDataParser.g4`）；
8. 新增三种注释（`#` 行注释 / `## ##` 块注释 / `### ###` 文档注释，文档注释内 `:tag` 是独立 token）。
   为此把 `SigilCore` 从 combined grammar 改成 parser grammar + `tokenVocab`（原因见「语法特征」）；
9. 阶段一语言构造：赋值与复合赋值、`null`、`const`、可省初始化的 `let`、键值对 `$(k: v)`、列表 `$[...]`、字典 `${k: v, ...}`、元组 `$(...)`、
   `in` 运算符、`try/catch/finally`、`switch/case/default`、`import`；同时删掉了悬空的 `goto`；
10. 语义约定落地：文档注释只认「贴语句前」、成对未闭合的构造以 EOF 兜底、程序与程序段（块）都有值、
   `import` 变成表达式以接收被导入程序的值；
11. 头文件是**独立语言**（`SigilHeader.g4` 为 combined grammar，自带词法与 parser）：第一行 `#命名空间`，随后
   `@名字(参数: 类型) -> 类型;` 声明外部内容；主语言只用 `include 'x.sigh';` 指向它（只允许在文件最前，可多条）。
   两边零 import，主语言词法里不再有 `NS_DECL` / `ARROW`；
12. 层标签：`<名字>` 贴在函数与四种循环前，`break` / `continue` 可用 `<名字>` 或 `<数字>` 跳到指定层
   （`return` 不参与，仍只返回值）；
13. 字符串前缀：`r`（原始，不转义）、`f`（插值，`{expr}` 求值）、`rf` / `fr`（兼任），词法层是四个独立 token；
14. 枚举与结构体都是**匿名值**，用 `let` 绑定：`let Color = enum { Red, Green = 3 };`、
   `let Point = struct { x: Number; y: Number; };`，字面量 `Point[ x -> 1, y -> 2 ]`；
   `var` 规则支持 `名字: 类型`，所以 `let a: Number = 1;` 也成立；
16. `throw <expr>`：抛错，值即错误对象，由 `catch (e)` 绑定；
17. 调用支持**命名实参**（位置实参只能写在命名实参之前）；形参支持两种不定长：
   `*rest`（收多余位置实参）与 `**named`（收多余命名实参）；
18. 解构：`let a, b = $[1, 2];` 按位置把列表/元组展开到多个名字；
19. 触发器：`when @名字(形参) { ... }`，外部触发时执行该 block；
20. **魔法名** `$add$`（类似 Python 的 `__add__`）：37 个名字固定在 `SigilMagicLexer.g4`，可在类体里绑定运算符/协议方法，
   语法层只认形状（`MAGIC_NAME : ':' 名字 ':'`），名字白名单由实现层定。
15. `expr` 只保留**运算与赋值**，其余原子表达式拆到 `atomExpr`（再分 `declAtom` / `controlAtom` / `dataAtom`）；
   所有原子都有值、都能参与运算。另有**形状分类**规则 `literal` / `typeRef` / `lvalue`，用于枚举值、类型位置、赋值左侧。

其余语言设计尚未改动。

## 目录

| 文件 | 作用 |
| --- | --- |
| `SigilCore.g4` | **组合 parser**（`tokenVocab = SigilLexer`）：只放入口 `program` / `endStatement` / `includeStatement` / `statement`，其余规则在下面 5 个分片里 |
| `SigilCommonParser.g4` | 通用小规则：`var` / `varList` / `labelPrefix` / `jumpLabel` / `pair` / `slice` / 形状分类 `literal` `typeRef` `lvalue` |
| `SigilDataParser.g4` | 数据与调用：`block` / `list` / `dict` / `tuple` / `paren` / 实参（`callArgs` `posArgs` `namedArgs` `namedArg`）/ `callExpression` / `exportExpression` / `importExpression` / `structInit` |
| `SigilDeclParser.g4` | 声明：形参四段（`argList` `argReqs` `argOpts` `argRest` `starParam` `namedRestParam` …）/ `enumExpression` / `structExpression` / `let` / `const` / `fun` / `class` |
| `SigilControlParser.g4` | 控制流与触发器：`if` / `try` / `switch` / 四种循环 / `return` / `break` / `continue` / `throw` / `when` |
| `SigilExprParser.g4` | 表达式本体：`expr`（运算符 + 赋值）与 `atomExpr` / `declAtom` / `controlAtom` / `dataAtom` |
| `SigilLexer.g4` | 主语言的**组合 lexer**：只负责装配，全部规则都在下面 5 个分片里（import 顺序即优先级） |
| `SigilPunctLexer.g4` | 标点：`() [] {} ; , : $ ? @ .` |
| `SigilOperatorLexer.g4` | 运算符：算术、位运算、比较、逻辑、自增自减、赋值与复合赋值 |
| `SigilCommentLexer.g4` | 三种注释 + 文档注释的 `DOC_MODE` 与全部 `DOC_*` token（lexical mode 只能在 lexer grammar 里，所以整组放在这里） |
| `SigilLiteralLexer.g4` | 字面量：数字（二/八/十六进制、小数、科学计数）、字符串（三种引号 + `r`/`f`/`rf`/`fr` 前缀 + 未闭合兜底）、`BOOLEAN`、`NULL` |
| `SigilMagicLexer.g4` | 37 个魔法名 token（`$add$`、`$str$` …），可重载集合固定，名单外不是名字 |
| `SigilKeywordLexer.g4` | 关键字 + `IDENTIFIER` + `WS`；标识符放在关键字之后，保证关键字优先 |
| `SigilHeader.g4` | **头文件是另一门独立的小语言**：combined grammar，自带词法与 parser，入口 `header()`；注释是 `//` `/* */` `''' '''`，`#` 只用于命名空间；与主语言零 import，只有主语言的 `include` 语句指向它 |

`.antlr/` 是 IDE 的 ANTLR 插件在 `.g4` 内容变化时自动重建的产物目录（实验确认：改内容必重建，仅 `touch` 不会），
已加入 `.gitignore`，不入库；如需彻底不再生成，要在插件设置里关掉自动生成或把输出目录指到 `build/`。

## 循环语法（含 Python 风格 `else`）

```
for let i = 0; i < 3; i++ { i; };
for ; i < 3; { i; };
for let i = 0; ; i++ { i; };
foreach x in $[1, 2, 3] { x; };
foreach k, v in m { k; };

while a < 3 { a++; } else { 0; };
do { a++; } while a < 3 else { 0; };
for let i = 0; i < 3; i++ { i; } else { 0; };
foreach x in $[1, 2, 3] { x; } else { 0; };
```

- `for` 是三段式，三段都是表达式，任一段可省（省掉就只留分号）：`for ; i < 3; { i; };` 省 init 与 update，
  `for let i = 0; ; i++ { i; };` 省条件（= 无条件，interpreter 侧要自己限步数）。
- 初始化段写 `let i = 0` 而不是 `i = 0`——**这门语言目前没有赋值运算符**（`SigilOperatorLexer.g4` 里只有
  `==` `!=` `++` `--`，没有裸 `=`），更新段靠 `i++` / `i--`。
- `foreach` 的变量可多个：`foreach k, v in m { k; };`。
- `for` / `foreach` / `while` / `do-while` 和 `if` 一样是**表达式**（可作值），当语句用时后面要补 `;`，
  因为换行不再是分隔符：`foreach m in $[1, 2] { if m > 1 { m; }; };`
- `else` 的语义与 Python 一致：**循环被 `break` 提前结束就跳过 `else`**，正常跑完才执行 `else`；`continue` 不改变这一点。
- `do-while` 的 `else` 写在 `while` 条件**之后**：`do { ... } while cond else { ... };`。

## 声明、赋值与空值

```
let a;                  # 只声明，不赋值
let b = 1;
const N = 10;           # 常量必须初始化
a = 2;                  # 赋值：优先级最低、右结合，所以 a = b = 1 可行
a += 3; a -= 1; a *= 2; a /= 2; a //= 2; a %= 3; a %%= 5; a **= 2;
a &= 1; a |= 2; a ^= 3; a ~= 1; a <<= 1; a >>= 1; a >>>= 1;
obj.name = 2;           # 左值可以是成员访问或下标
arr[0] = 3;
let n = null;
```

赋值只是语法上成立，「左值必须是可写目标」「const 不可再赋值」「null 参与运算时的规则」都留给实现层的语义检查。

## 列表、字典、元组与键值对

四种字面量都带 `$` 前缀，与「索引/切片」用的方括号、程序段用的花括号区分开：

```
let l = $[1, 2, 3];                   # 列表
let e = $[];
let d = ${name: 'x', age: 3};         # 字典：key: value
let ed = ${};
let t = $(a, b, c);                   # 元组（2 元及以上）
let one = $(a);                       # 一元组
let none = $();
let p = (k: 1);                       # 键值对类型
```

`$(` 后面出现 **冒号** 就是键值对，出现 **逗号或右括号** 就是元组，二者不歧义：

| 写法 | 节点 | 说明 |
| --- | --- | --- |
| `$[a, b]` | `list` | 列表，可空 |
| `${k: v, ...}` | `dict` | 字典，每项是 `dictEntry`（`键: 值`），可空 |
| `$(a)` / `$(a, b, c)` / `$()` | `tuple` | 元组，**含一元组与空元组** |
| `(k: v)` | `pair` | 键值对类型（不带 `$`） |
| `(x)` | `paren` | 括号分组 |
| `f(a, b)` / `fun (x, y)` | `argList` | 实参 / 形参，0..n |
| `class (A, B)` | `typeRef (',' typeRef)*` | 基类列表（至少一个，可点分），支持多继承 |

**方法约定**：类体里 `fun` 定义的方法，**第一个形参始终自动接收当前实例**（调用方不传），
惯用名 `self`：

```
let Vec = class (Object) {
    let $init$ = fun (self, v) { self.x = v };      // Vec(1) → self=实例, v=1
    let $add$ = fun (self, o) { Vec(self.x + o.x) }; // a + b → self=a, o=b
    let $str$ = fun (self) { f'Vec({self.x})' };
};
```

字段也可以省略 `self.` 直接写名字（作用域里有隐式 `self`），但形参要显式列出。

**`is` 运算**：`值 is 类型` 返回 `Bool`，右侧是类型名（与注解同一套名字）：

```
1 is Number        # true
$(1, 2) is Tuple   # true
$[1] is List       # true
null is Void       # true
Vec is Class       # true（类本身）
Vec(1) is Object   # true（所有实例的根）
pf is Func         # true
1 is String        # false
1 is Nope          # 运行时错误：未知类型 Nope
```

**类型注解在运行时校验**：`fun (x: Number)` 调用时检查实参类型，类型名不存在则报
`未知类型 X（参数 x）`，不匹配报 `参数 x 期望 Number，得到 String`。

| 类型 | 对应值 |
| --- | --- |
| `String` | `'文本'`、`f'…{expr}…'` |
| `Number` | `1`、`3.14`、`0xFF` |
| `Bool` | `true` / `false` |
| `Tuple` | `$(1, 'two')` |
| `List` | `$[1, 2]` |
| `Dict` | `${a: 1}` |
| `Void` | `null`（值 `null`，类型 `Void`） |
| `Object` | 所有实例的根（除 `Void` 外都算） |
| `Class` | 类本身，如 `Vec` |
| `Func` | 函数 / 原生函数 |

内建类型名大小写不敏感（`String` / `string`、`Number` / `number` 等价），也可写已定义的类名（含点分）。
`List` 与 `Tuple` 严格区分：`$[...]` 是 `List`，`$(...)` 是 `Tuple`。

**数字精度**：整数是**任意精度**（`2 ** 100`、`fib(1000)` 都不会溢出），小数走双精度浮点；
字面量不带小数点/指数就当整数。除法与 Python 一致——`/` 返回浮点，`//` 向下取整、`%` 结果符号同除数：

```
2 ** 100        → 1267650600228229401496703205376
7 / 2           → 3.5
7 // 2          → 3
-7 // 2         → -4
-7 % 3          → 2
0xFF + 0b1010   → 265
```

`a[0]`、`a[1:2]` 仍是下标与切片（没有 `$`）。

## 解构

左边写多个名字、右边给一个列表/元组时，按位置展开（语法上就是 `let varList = expr`）：

```
let a, b = $[1, 2];        # a = 1, b = 2
let x, y, z = $[1, 2];     # 数量不匹配由实现层报错
const p, q = f();          # 右边是元组时同理
```

## 表达式与形状分类

`expr` 里只放**运算与赋值**（约 17 条），其它原子表达式拆到下面三层；所有原子都有值，都能参与运算：

```antlr
expr      : 成员/下标 · 一元 · 二元(算术/位/比较/逻辑) · in · 赋值 · atomExpr ;
atomExpr  : declAtom | controlAtom | dataAtom ;
declAtom  : let / const / fun / class / enum / struct ;
controlAtom : if / try / switch / while / do-while / for / foreach / return / break / continue ;
dataAtom  : 标识符 / 调用 / 结构体字面量 / import / @导出 / 数字 / 字符串 / 布尔 / null / 块 / 列表 / 字典 / 键值对 / 元组 / 括号 ;
```

效果：

```
let v = 1 + if a { 2; } else { 3; };      # 控制流的返回值参与加法
x = if a { 1; } else { 2; };             # 赋值右侧
while try { 1; } catch { 0; } { break; }; # 条件里放 try
if let x = 1 { 1; };                     # 条件里放声明（语法合法，语义由实现层定）
```

只有少数位置对**形状**有要求，用这些分类规则表达：

| 规则 | 允许的内容 | 用在哪 |
| --- | --- | --- |
| `literal` | 标量字面量（数字/字符串/布尔/null，可带正负号） | 枚举值 |
| `typeRef` | 类型名，可点分（`Number`、`qq.Message`） | `let a: Number`、`fun (x): Number`、类继承 |
| `lvalue` | 可写目标：标识符 + 成员/下标链（`a`、`a.b`、`a[0].c`） | 赋值左侧 |
| `declExpr` | `let` / `const` / `fun` / `class` / `enum` / `struct` | 文档与工具识别（语法上都在 `expr` 里） |
| `controlExpr` | `if` / `while` / `do-while` / `for` / `foreach` / `switch` / `try` / `return` / `break` / `continue` | 同上 |

所以唯一的硬限制是：**赋值左边必须是 `lvalue`**（`1 = 2` 报错），以及枚举值只收字面量。

## 函数与调用

```antlr
// 形参：必需 → 带默认值 → *位置收集 → **命名收集（顺序固定）
argList   : '(' argReqs? argOpts? argRest? ')' ;
requiredParam : var ;                 // 名字[: 类型]
optionalParam : var '=' expr ;        // 名字[: 类型] = 默认值
starParam     : '*' var ;             // *rest：收多余的位置实参
namedRestParam: '**' var ;            // **named：收多余的命名实参

// 实参：位置实参只能写在命名实参前面
callArgs : '(' posArgs? namedArgs? ')' ;
namedArg : IDENTIFIER ':' expr ;
```

```
let f = fun (a: int, b: int = 0, *rest, **named) { a + b; };
f(1, 2);                  # 位置实参
f(1, b: 5);               # 位置在前、命名在后
f(1, 2, 3, 4);            # 多出来的位置实参进 rest
f(1, b: 5, extra: 1);     # 多出来的命名实参进 named
@qq.send(text: 'hi');     # @导出 调用同样支持命名实参
```

顺序规则（都在语法层强制，写反了直接解析失败）：

| 位置 | 允许 | 写反的后果 |
| --- | --- | --- |
| 实参 | 位置实参 → 命名实参 | `f(b: 2, 1)` ❌ |
| 形参 | 必需 → 带默认值 → `*rest` → `**named` | `fun (a = 1, b)` ❌、`fun (**k, *r)` ❌ |

- `*rest` 与 `**named` 各自最多一个，且 `*` 必须在 `**` 之前
- 绑定的容器类型（列表/元组、字典）由实现层决定
- `*` / `**` 复用乘号与幂号 token——形参位置没有左操作数，不会歧义

## 魔法名与运算符重载

`$名字$` 这种两侧带 `$` 的形式是**魔法名**，用来绑定运算符和内建协议，相当于 Python 的 `__add__` / `__str__`：

```
let Vec = class (Object) {
    let $add$ = fun (o) { Vec(x + o); };       # a + b
    let $sub$ = fun (o) { Vec(x - o); };       # a - b
    let $eq$  = fun (o) { x == o.x; };         # a == b
    let $str$ = fun () { "Vec(" + x + ")"; };  # 转字符串
    let $len$ = fun () { 1; };                 # 长度
};

let v = Vec(1);
let w = v + Vec(2);        # 调用 v.$add$(Vec(2))
let s = str(w);            # 调用 w.$str$()
```

- **可重载的集合是固定的**：下面 37 个名字各自是一个独立 token（`SigilMagicLexer.g4`），
  名单外的 `$foo$` 不是名字，直接语法错误——不会出现「语法通过但运行时不认」的情况
- 定界符是 `$`：两侧 `$` 必须紧贴名字，`$ add$` 不算魔法名；也不会和三段切片 `a[x:y:z]` 冲突
- 能出现的位置：变量/形参声明、表达式（当普通名字用）、成员调用 `v.$add$(2)`、赋值目标

| 名字 | 触发时机 |
| --- | --- |
| `$add$` `$sub$` `$mul$` `$div$` `$idiv$` `$mod$` `$pmod$` `$pow$` | 二元算术（`+ - * / // % %% **`） |
| `$band$` `$bor$` `$bxor$` `$bnot$` `$shl$` `$shr$` `$ushr$` | 位运算（`& \| ^ ~ << >> >>>`） |
| `$neg$` `$not$` | 一元运算（`-x`、`!x`） |
| `$and$` `$or$` | 逻辑运算（`&&`、`\|\|`） |
| `$eq$` `$seq$` `$ne$` `$lt$` `$le$` `$gt$` `$ge$` | 比较（`== === != < <= > >=`） |
| `$contains$` | `k in x` |
| `$getitem$` `$setitem$` | `x[k]` 读 / 写 |
| `$len$` `$call$` | `len(x)`、`x(...)` |
| `$iter$` `$next$` | `foreach` 迭代 |
| `$str$` `$bool$` `$hash$` | 转换 |
| `$init$` | 构造（`C(...)` 时调用） |

## 触发器 `when`

```
when @message(from, text) { @reply(text); };    # 收到消息：from/text 由外部传入
when @ping { @reply('pong'); };                 # 不关心参数时可省括号
when @qq.message(from, text) { ... };           # 名字可以点分
```

- `when` 后是 `@名字`（可点分），括号里是形参名（可带类型，可省略）
- 外部调用这个名字时执行后面的 block，实参按位置绑定到形参
- 同一个名字注册多个处理块的行为（覆盖还是叠加）留给实现层

## 枚举与结构体

两者都是**匿名值**，和 `fun` 一样靠 `let` 绑定名字——不是 C 那种 `enum Color { ... }` 的声明式写法：

```
let Color = enum { Red, Green, Blue };
let Status = enum { Ok = 0, Failed = 1 };
let c = Color.Red;                       # 成员照常走 expr.name

let Point = struct { x: int; y: int; };  # 字段：名字: 类型;（类型可省）
let p = Point[ x -> 1, y -> 2 ];         # 字面量：方括号、字段用 ->
let x0 = p.x;
```

- `enum` / `struct` 后面**不跟名字**，名字由外层的 `let` 给它；所以它们也能直接当别的表达式的值
- 枚举项之间用逗号，可显式 `= 值`（不给就按 0 起递增）；空枚举合法
- 结构体字段之间用 `;`；字面量写成 `Point[ 字段 -> 值, ... ]`（空 `Point[ ]` 也合法）
- 字段用 `->`（不是 `=`），所以 `P[ x -> 1 ]` 不会再和「下标里的赋值」混淆，单字段也稳；
  `P[0]` 仍是下标、`P[i: j]` 仍是切片
- 字段缺失、多余字段、类型不匹配、枚举值冲突，都是实现层的语义检查

## 字符串与前缀

三种引号：`'…'`、`"…"`、`` `…` ``，支持 `\'` `\"` `` \` `` `\\` `\n` `\t` 转义。

前缀共四种，**必须紧贴引号**（中间不能有空格）：

| 前缀 | 含义 |
| --- | --- |
| 无 | 普通字符串，转义生效 |
| `r` | 原始字符串：不解释转义，`r"C:\new"` 就是反斜杠 + n |
| `f` | 插值字符串：`{表达式}` 是占位符，求值时二次解析；`{{` `}}` 表示字面花括号 |
| `rf` / `fr` | 两者兼任 |

```
let a = "普通";
let b = r"C:\path\new";                      # 原样保留，不解释 \n
let c = f"你好 ${@event('sender_name')}，共 ${1 + 2} 条";
let d = rf"raw ${x}";
```

- 前缀在词法层就是不同 token：`STRING` / `RAW_STRING` / `FORMAT_STRING` / `RAW_FORMAT_STRING`，
  所以 AST 直接能看出是哪种，不用回头再切字符串
- 只有这四种组合合法：`rrr"x"`、`x"y"` 都不成立（会拆成标识符 + 字符串，报语法错）
- `${…}` 里的内容是**主语言自己的表达式**，由解释器在求值时用同一套 parser 二次解析；
  `include` / `import` 的路径只接受普通字符串
- 未闭合的字符串吃到一个 EOF 为止的 `STRING_UNCLOSED` token，语法层因此只报一个干净错误

## try / switch / import / throw

```
try {
    if bad { throw $['boom', 500]; };          # throw 的值就是错误对象
} catch (e) {
    @print(e);                                  # e 绑定到被抛出的值
} finally { ... };
```

条件取值就用 `if`/`else`——它本身就是有值的表达式，所以不再需要三元运算符：

```
let label = if score > 60 { 'pass' } else { 'fail' };

try { @ai('hi'); } catch (e) { @print(e); } finally { @log('info', 'done'); };
try { 1; } catch { 0; };              # catch 的参数可省

switch cmd {
    case 'hi':  @reply('hi'); break;
    case 'bye': @reply('bye');
    default:    @reply('?');
};

let lib = import 'lib.sig';           # import 是表达式，返回被导入程序末尾表达式的值
```

## 程序段与程序值

花括号块是**程序段**：自带变量作用域，末尾可以有一个裸表达式作为它的值。它同时是表达式，所以既能当语句，也能取值：

```
let v = { let a = 1; a + 1 };     # 块的值 = 2
{ let t = 0; foreach x in $[1, 2] { t += x; }; t };   # 程序段当语句
let r = if cond { 1 } else { 2 }; # if 的块带尾表达式，整条 if 也有值
let f = fun (x) { x + 1 };        # 函数体的尾表达式就是返回值
```

`program` 同理：**末尾的裸表达式是本程序的值**。

```
# lib.sig
let base = 40;
base + 2          # ← 程序的值 = 42
```
调用方用 `import` 表达式接住它：`let v = import 'lib.sig';`

「有独立作用域」「`const` 不可再赋值」「尾表达式的值如何传」这些是语义，语法层只保证形状；
块作为语句时仍需 `;`（它是表达式语句），作为程序末尾的裸表达式时不用。

## 层标签与跨层跳转

`<名字>` 贴在**函数**或**循环**前面，给这一层起个名：

```
<outer> for let i = 0; i < 3; i++ {
    for let j = 0; j < 3; j++ {
        break <outer>;          # 直接跳出外层 for
    };
};

<read> while x < 10 { x++; };
<poll> do { x--; } while x > 0;
<each> foreach v in $[1, 2] { continue <each>; };
<f> fun (x) { break <f>; };     # 标签也能贴在函数上：提前结束该函数
```

跳转目标两种写法：

| 写法 | 含义 |
| --- | --- |
| `break <名字>` / `continue <名字>` | 作用到该名字标记的那一层 |
| `break <数字>` / `continue <数字>` | 按层数跳，**0 = 最内层**，1 = 外一层，依此类推 |

约束与细节：

- `return` **不参与**跨层跳转，仍然只返回值：`return x + 1;`（`return <1>` 会报错）
- 不带尖括号时语义不变：`break;` / `continue;` 作用在最内层（等价于 `<0>`）
- 标签只能写在函数与四种循环（`while` / `do-while` / `for` / `foreach`）前面：`while <o> x { }` 是错的
- 尖括号里只接受**名字或数字**：`break <a + b>` 报错
- 小坑：`break <o;`（漏了 `>`）不会报语法错——`break` 本身是表达式，`<` 会被解析成比较运算符；
  怎么判是运行期的事，写的时候留意
- 标签除了循环，也允许贴在函数上（`<f> fun (x) { … };`，`break <f>;` 提前结束该函数）
- 语义由实现层负责：标签重名、目标层不存在、数字超出层数，都是运行期错误

## 注释

| 写法 | 类型 | 说明 |
| --- | --- | --- |
| `# 文字` | 行注释 | 到行尾，丢弃（进隐藏通道） |
| `## ... ##` | 块注释 | 可跨行、不嵌套，丢弃 |
| `### ... ###` | 文档注释 | 走**隐藏通道**：parser 不消费，`DOC_*` 仍是独立 token（`:tag` 可读） |

行注释为什么不用 `//`：`//` 已经是整除运算符（`OP_EDIV`），所以主语言用 `#`。
**头文件语言是另一门语言，注释反而是 `//` / `/* */` / `''' '''`**——两边各自独立，互不影响。

文档注释里以 `:` 开头的标识符会切成独立 token，已登记的有：

| tag | 用途 | tag | 用途 |
| --- | --- | --- | --- |
| `:brief` | 一句话摘要 | `:note` | 备注 |
| `:param` | 参数说明 | `:see` | 相关引用 |
| `:return` | 返回值说明 | `:author` | 作者 |
| `:throws` | 可能抛出的错误 | `:since` | 起始版本 |
| `:example` | 用法示例 | `:todo` | 待办 |
| `:type` | 类型说明 | `:deprecated` | 废弃说明 |

没登记的 `:名字` 归到 `DOC_TAG_OTHER`，不报错，留给前端自己解释。

位置与边界：

- **只能贴在语句前**：`### ... ###` 紧贴某条语句（中间只有空白/换行）时，由 AST 构建器挂到该语句上；
- 其余位置（文件末尾、`}` 之前、两条语句之间、甚至表达式中间）一律**退化为普通注释**：因为文档注释整段在
  隐藏通道里，parser 根本不看它，所以**任何位置都不会报错**，构建器无视即可；
- 归属规则只有一条：`docComment` 在一个语句的首 token 左侧、且中间没有其他可见 token → 挂载；否则丢弃；
- 除 `:tag` 外都是普通文本：`时间 12:30` 这种冒号后跟数字的写法不会被误认成 tag（`DOC_TEXT` 里 `':' ~[\p{Letter}_]` 兜住）；
- **成对但未闭合的构造以 EOF 兜底**：
  - 未闭合的 `##` 块注释 → 一直匹配到文件末尾，当注释吞掉（`BLOCK_COMMENT_UNCLOSED`）；
  - 未闭合的 `###` 文档注释 → 停在文档模式里吃到文件末尾，反正 parser 看不见，不报错；
  - 未闭合的字符串 → 吃到一个 EOF 为止的独立 token（`STRING_UNCLOSED_{S,D,B}`），parser 不认识它，
    于是报一个干净的语法错误，而不是一串 token recognition error；
  - 括号类 `( [ {` 仍按语法报 `mismatched input '<EOF>'`（语法层没做宽松兜底）。

## 头文件（独立语言）与 `include`

头文件（约定后缀 `.sigh`）声明脚本会用到的**外部内容**，只声明、不执行。
它在语法上是**另一门小语言**：自己的词法、自己的 parser、自己的入口 `header()`，与主语言零 import。
两者唯一的联系在**主语言**这边——脚本头部的 `include 'x.sigh';`，解释器读到它再换用头文件语言的 parser 去解析。

```text
#qq                          ← 第一行可见内容必须是命名空间声明（独占一行）
### :brief 发送消息 ###
@send(scope: str, target: str, text: str) -> bool;
@qq.now() -> int;
@ai(prompt: str, remember: bool) -> str;
```

- **第一行必须是 `#命名空间`**：外部程序注册导出时声明同一个命名空间，头文件与它对齐；可点分（`#qq.send`），
  也可写成 `#qq;`。这一行必须独占一行——后面再跟文字会被当成行注释，于是报 `missing NS_DECL`
- 每条：`@名字(参数...) [-> 返回类型];`，名字可写全名（`@qq.send`）也可只写名字（`@send`，按命名空间补全）
- 参数可只写名字（`@f(a, b);`），也可带类型（`a: str`）；返回类型可省
- 类型名是自由标识符、可点分（`qq.Message`），语法层**不校验**类型体系，只把它当线索
- 头文件语言**有自己的注释语法**（`#` 在本语言里只用于命名空间）：
  `// 行注释`、`/* 块注释 */`、`''' 文档注释 '''`；三者都进隐藏通道，文档注释仍可被工具读到

脚本里用 `include` 导入，**只能放在文件最前面**，可多条，顺序即加载顺序：

```
include 'qq.sigh';
include 'ai.sigh';
@qq.send('group', 'hi', 'hello');
```

三条约束：

1. **位置由语法强制**：`program : includeStatement* statement* expr? EOF`，`include` 写在语句之后直接报错——
   这样「先等连接、再执行」才有确定语义；
2. **运行时等待**：解释器启动后，先等头文件里声明的**所有导出**都被外部程序注册并连接成功，才开始执行脚本；
3. **给工具用**：头文件就是自动补全与静态分析的数据源（名字、参数名、arity、类型线索）；
   `parser.header()` 是独立入口，与 `parser.program()` 并列。

## 已实测通过的样例

以上全部用 ANTLR 4.13.2 生成 Java 目标、`javac` 编译、自写驱动 `parser.program()` 实跑验证：

```
### :brief 示例程序
:note 覆盖循环、循环 else、break/continue、导出调用与三种注释
###
let a = 1;            # 行注释
## 块注释也可以跨行写 ##
let f = fun (x) { return x + 1; };
for let i = 0; i < 3; i++ { i; };
for ; i < 3; { i; };
foreach x in $[1, 2, 3] { x; };
foreach k, v in m { k; };
while a < 10 { a++; };
if a < 2 { a; } else { 0; };
while a < 3 { a++; } else { 0; };
do { a++; } while a < 3 else { 0; };
for let i = 0; i < 3; i++ { i; } else { 0; };
foreach x in $[1, 2] { x; } else { 0; };
foreach x in $[1, 2] { if x > 1 { break; }; } else { 0; };
foreach x in $[1, 2] { if x < 2 { continue; }; };
<outer> for let i = 0; i < 3; i++ { break <outer>; };
<label> foreach v in $[1, 2] { continue <label>; };
let total = 0;
foreach x in $[1, 2] { total += x; };
let d = ${a: 1, b: 2};
let a2, b2 = $[1, 2];
let adder = fun (x: int, y: int = 0, *rest, **named) { x + y; };
let s0 = adder(1, y: 2);
when @message(from, text) { @reply(text); };
let Vec = class (Object) { let $add$ = fun (o) { 1; }; let $str$ = fun () { 'v'; }; };
let Color = enum { Red, Green = 3 };
let Point = struct { x: int; y: int; };
let pt = Point[ x -> 1, y -> 2 ];
let c0 = Color.Red;
let raw = r"C:\tmp\new";
let greet = f"hi ${name}";
let label = if 'a' in d { 'has' } else { 'none' };
try { @print(label); } catch (e) { 0; };
switch label { case 'has': @print(total); default: 0; };
let text = @event('text');
if @flag('mentioned') { let ans = @ai(text); @reply(ans, true, true); };
@remember('chat', 'last', text);
@print('debug', @memory('chat', 'last'));
@stop();
```

反例（应当解析失败）：`1⏎2`（换行不再分隔语句）、`for i in x { }`（for 必须三段分号）、
`foreach x [1] { }`（缺 `in`）、`fun f(x) { }`（`fun` 是匿名函数，写成 `let f = fun (x) { };`）。

## 命名沿革

这门语言从 TIE 的 ANTLR 语法改出来，名字换过两次：

`TIE`（原项目）→ `OQL`（OpenQQ Language）→ **`Sigil`**（符印语，2026-11-29 定名）

叫 Sigil 的理由：这门语言最显眼的特征就是各种**前导符号**——`$add$` 魔法名、`@名字` 对外接口、
`<标签>` 层名、`#命名空间` / `#注释`、`$[...]` `$ {...}` `$(...)` 字面量。这些符号在英文里正是 sigil（符印）。

文件与 grammar 名一并改成 `Sigil*` 前缀，当前布局：

| 词法（lexer） | 语法（parser） |
| --- | --- |
| `SigilLexer.g4`（装配） | `SigilCore.g4`（装配 + 入口） |
| `SigilPunctLexer.g4` | `SigilCommonParser.g4` |
| `SigilOperatorLexer.g4` | `SigilDataParser.g4` |
| `SigilCommentLexer.g4` | `SigilDeclParser.g4` |
| `SigilLiteralLexer.g4` | `SigilControlParser.g4` |
| `SigilMagicLexer.g4` | `SigilExprParser.g4` |
| `SigilKeywordLexer.g4` | `SigilHeader.g4`（独立小语言） |

## 语法特征与约束

- **换行不是分隔符**：`NEWLINE` token 已删除，`\r` `\n` 并入 `WS` 隐藏通道；`endStatement` 简化成 `';'`，
  `program` / `block` / `list` / `tuple` / `paren` / `varList` / `let` / `class` 里的 `NEWLINE*?` 引用全部删掉。
- **表达式式语言**：`let` / `fun` / `class` / `if` / `while` / `do-while` / `for` / `foreach` / `return` 都是 expr 的候选，
  语句只是 `expr endStatement`。
- 代码块 `{}` 是程序段（见上）；字面量带 `$` 前缀：`$[...]` 列表、`${...}` 字典、`$(...)` 元组/键值对；
  圆括号本身只做分组，`argList`（0..n）用于调用与形参。`class` 继承用 `: expr, expr { }`。
- `expr [ slice ]` 做下标与切片，`expr . name (args)` 做方法调用。
- `fun` 是匿名函数：`let f = fun (x) { ... };`，没有 `fun 名字(...)` 的形式（用户明确不需要具名函数）。
- 赋值是 `expr` 里优先级最低、右结合的候选；`in` 与比较运算同级。
- **没有三元运算符**：条件取值直接用 `if`/`else`（它就是表达式，有值），无需 `? :`。
- `in` 是二元运算符，和 `foreach ... in ...` 不冲突：`foreach` 后面是 `varList KEY_IN expr`。
- `@xxx(...)` 导出是**表达式**（`# ExportExpr`），不再是单独的语句规则：这样 `let t = @ai(...)` 才写得出来，
  而 `@print(...);` 这种语句形态由「表达式 + `;`」自动覆盖，不必再有一条只在语句位置生效的规则。
- 四条循环规则都带 `( KEY_ELSE block )?`；`else` 只认紧随其后的一对 `{}`，不像 `if` 那样可以接 `else if`。
- `break` / `continue` 也是**表达式**（`breakExpression` / `continueExpression`），所以既能写成语句 `break;`，
  也能出现在任何表达式位置；它们作用于最内层循环，出现在循环之外是**语义错误**，语法层不拦（留给解释器检查）。
- 花括号让 `else` 归属明确：`if a { while b { } else { }; } else { }` 里内层 `else` 属于 `while`、外层属于 `if`，
  ANTLR 生成时无歧义告警（已实测三种嵌套组合）。
- 空值/类型系统/异常/Bot 宿主 API（收发消息、记忆、AI 调用）目前**都不存在**，这是 Sigil 要补的部分。
- **词法与语法已拆开**：`SigilCore` 是 parser grammar（`tokenVocab = SigilLexer`），`SigilLexer` 是独立 lexer grammar。
  原因是文档注释的 `:tag` 必须靠 ANTLR 的 lexical mode 切词，而 mode 只能定义在独立的 lexer grammar 里——
  `import` 进来的 lexer 带 mode 会直接报 `M is not a recognized mode name`（实测）。生成顺序因此变成先 lexer 后 parser。
- 三份 grammar 的 target 现为 `options { language = Cpp; }`（对应 C++ 实现）；要生成别的目标
  就改这一行，命令行 `-Dlanguage=` 会被它覆盖。

## 已修复的问题：关键字被 `IDENTIFIER` 吃掉

原状：`let a = 1;` 里 `let` 的 token 是 `IDENTIFIER` 而非 `KEY_LET`，所有带关键字的程序都解析失败。
根因是 ANTLR 的 import 合并顺序——**引用方自己写的规则排在 import 进来的规则之前**，等长匹配时先定义者胜，
而 `IDENTIFIER` 原先就写在 `SigilLexer.g4` 里，`KEY_*` 是 import 来的。

修法：让 `IDENTIFIER` 排在所有关键字**之后**。当前做法是把关键字和 `IDENTIFIER` 放在同一个分片
`SigilKeywordLexer.g4` 里、`IDENTIFIER` 写在最后——ANTLR 在同一 grammar 内按书写顺序决定等长匹配的胜者：

```
KEY_LET : 'let' ;
...
IDENTIFIER : [_\p{Letter}]+ [\p{Letter}_0-9]* ;
```

实测 token 流：`for foreach in let` → `'for'` `'foreach'` `'in'` `'let'`，全部是关键字；
`let a = 1;`、`if ... else ...`、`while ...`、`fun (x) {...}` 均能正常解析。

## 已修复的问题：布尔字面量永远匹配不到

原状：`SigilLexer.g4` 写的是 `TRUE : 'true' ; FALSE : 'false' ; BOOLEAN : TRUE | FALSE ;`，而 parser 引用的是 `BOOLEAN`。
lexer 规则按定义顺序匹配，`true` 永远先被 `TRUE` 吃掉，`BOOLEAN` 根本产不出来，
于是 `let b = true;`、`@print(true)` 都报 `no viable alternative`。修法：布尔只留一个 token ——
`BOOLEAN : 'true' | 'false' ;`，删掉 `TRUE` / `FALSE`。

## 工具链与自测方法

- 生成解析器：`scripts/gen.sh cpp src/parser`（ANTLR jar 缓存在 `~/.local/share/antlr/`；
  grammar 里 `options { language = Cpp; }` 已是默认目标，换目标时脚本只改副本）
- C++ 目标需要 `antlr4-runtime`（Arch: `pacman -S antlr4-runtime`）
- 构建：`cmake -S src -B build && cmake --build build -j8`
- 冒烟：`./build/sigil-cpp examples/hello.sig`
- 语义用例：`scripts/test-cpp.sh`（比对 `tests/cases/*.out`）

语法本身可用任意 ANTLR 目标自测：`scripts/gen.sh java` 会生成 Java 解析器到 `gen/java/`。
