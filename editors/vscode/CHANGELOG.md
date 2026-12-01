# Changelog

## 0.5.10 - 2026-12-01

- 修复杂 f-string（插值内嵌套 f-string / 花括号）高亮错乱：
  - `emitFString` 找插值结束 `}` 用 `find('}')`，插值里再有 `{`（如
    `{if isGroup { f"在群{groupId}中" }}`）会提前截断，内层词法对残缺文本
    跑出碎片 token（`sG`、`oup { f` 之类），高亮整体错位；
    现改为按深度配对（跳过内层 f-string 的引号体与其中的花括号）
  - 插值内部再遇到 f-string token 时递归 `emitFString` 展开
    （之前整块被标成 punctuation，中文段颜色错误）
  - 修复后逐字节核对：整个 f-string 无空洞（除空格）无重叠，
    内层插值 `{groupId}`、`{text}` 均为正确 variable 色

## 0.5.9 - 2026-12-01

- 头文件支持 `///` 文档注释：紧贴声明上一行起，每行 `///` 前缀；行内 `:name text`
  给参数加解释，多行同名合并。配套：
  - 解释器新增 `--header-docs <文件>`，输出声明的 JSON（name/isTrigger/params/summary/paramDocs）
  - 插件补全的 detail 与 documentation 直接显示 summary 与参数解释
  - 悬停在 `@名字` / `~@名字` 上显示该声明的头文件文档（Markdown 列表）
  - 未保存的脏头文件回退纯正则解析（无文档但补全可用）

## 0.5.8 - 2026-12-01
- 修 `#bot` 命名空间逐字符变色（b 一个色、ot 另一个色）：SigilHeader 的 NS 词法规则
  会把行尾换行符吃进 token（`#bot\n` 长度 5），高亮端按 4 字节发 function，
  跨到下一行的部分被插件"跨行截断"压成 1 字符 —— 只有 b 拿到语义色，ot 露给
  TextMate 变成另一色。解释器发 NS 前先剥离尾部 \n/\r/;，
  `#` punctuation + 名字整体 function，一个字符都不漏

## 0.5.7 - 2026-12-01

- 修打 `@g` 时 `~@get_message` 不出现在候选里：label 的 `~@` 前缀会干扰 VS Code
  的模糊过滤，补全项现在显式设置 `filterText` 为纯名字（如 `get_message`），
  打 `@g` / `~@g` 都能稳定命中；显示名仍带前缀便于辨认

## 0.5.6 - 2026-12-01

- 修语义 token 的相邻丢弃 bug：同行不重叠判定写成 `col <= lastEnd`，把**紧贴前一个
  token** 的 identifier（如 `(text` 里紧贴括号的 `text`）误判为重叠丢弃，
  该名字失去语义高亮、回退成 TextMate 的另一套颜色 —— 这就是参数里只有 `text`
  颜色不同的原因。改为 `col < lastEnd`（真正重叠才丢弃）

## 0.5.5 - 2026-12-01

- 触发器补全自动带全部参数：选 `~@get_message` 插入
  `get_message(${1:text}, ${2:nick}, ..., ${7:atSelf}) {$0}`，Tab 逐个跳占位；
  形参按位置绑定，占位里的名字就是脚本里能直接用的变量名。导出补全仍只插名字

## 0.5.4 - 2026-12-01

- 修 `@` 补全回车后多出一个 `@`（`when @@chat.save`）：补全项的显示名带 `@`/`~@` 前缀，
  但 VS Code 的替换范围只覆盖 `@` 后面的单词，插入时前缀被原样保留 → 变成 `@@`。
  现在显示名保留前缀（列表里好认），插入文本只写名字本身

## 0.5.3 - 2026-12-01

- 修 `@` 补全不识别 include 的头文件：之前只扫当前文档的声明，现在解析脚本里的
  `include 'xxx.sigh'`（相对脚本目录，兜底工作区根与已打开的头文件编辑器——
  未保存的修改也能补全），`@memory.set`、`~@get_message` 等按头文件声明提示，
  带参数与返回类型说明；触发器补全带 `~@` 前缀

## 0.5.2 - 2026-12-01

- 修 `.sigh` 头文件语义高亮错乱：之前把头文件喂给主语言的 `--tokens`（把 `#bot`、`~@` 当脚本词法读），
  现在按 languageId 分发到新的 `--tokens-header`；导出/触发器名着 function、类型着 type、注释着 comment

## 0.5.1

- 修格式化对 `switch` 的处理：switch 的 `{}` 现在按块排版（换行 + 缩进），
  之前被当成普通花括号，排成 `switch x{case 1: ...` 一行
- `:` 前不再留空格（`case 1:` / `default:` / `name: Type`）
- 块收尾空格细分：`};` / `})` / `},` 不加空格，`} else {` 加空格
- 单行 switch 实测：格式化前后都输出 `two`


## 0.5.0

- **格式化**：`Shift+Alt+F` 或右键「格式化文件」，保存时格式化也走同一实现
- 格式化不是正则重排，而是解释器 `sigil-cpp --format`：词法 + 语法树决定哪里换行、几层缩进，
  只有 block 才换行（`${}` 字典、`$[]` 列表保持紧凑），层标签 `<outer>` 紧贴，
  `*rest` / `**named` 不加空格，`} else {` 同行；保留原文空行分段
- 解析失败时原样返回，不会把写坏的代码"格式化"得更坏；输出保证幂等
- 新增命令 `Sigil: 格式化文件`，并把 `[sigil]` 的 `editor.defaultFormatter` 指向本插件
- 语言侧新增 `scripts/test-format.sh`：对全部示例与用例做「格式化 → 幂等 → 仍可运行」回归


## 0.4.5

- **输入即弹候选**：`configurationDefaults` 里默认打开 `editor.quickSuggestions`（other: on）、
  `editor.quickSuggestionsDelay: 10`、`editor.suggestOnTriggerCharacters`、`editor.suggest.showKeywords`，
  打字时自动出现候选列表，不必按 Ctrl+Space
- 兜底：若检测到用户把 `editor.quickSuggestions` 关了，则在输入标识符字符后主动
  `editor.action.triggerSuggest` 补触发（用户设置仍然优先，不会被强行改写）


## 0.4.4

- 补全前的关键字现在带骨架，选中即展开：`let` / `const` / `fun` / `class` / `enum` / `struct` /
  `if` / `while` / `do` / `for` / `foreach` / `switch` / `try` / `throw` / `when` / `import` /
  `include` / `return`（共 18 个可展开片段），纯关键词（`else` `in` `is` `case` 等）仍为 Keyword 项
- 关键字项加 `sortText`，稳定排在变量与内置导出之前
- 片段文件精简为组合型（`if` 多分支、`try/finally`、`switch` 多分支、`let:` 带类型、`fun:` 带类型、
  `魔法名`、`方法`、`when @main` 等），避免与补全列表重复
- 若列表里看不到关键字：检查 `editor.suggest.showKeywords`（VS Code 设置）是否被关掉


## 0.4.3

- 普通注释（`#` / `##` / `###` 正文）颜色压暗一档：`#6A9955` → `#5A7050`，
  TextMate 与语义两条通道同时调整；文档注释的 `:tag` 仍保持亮青 `#4EC9B0`，对比更明显


## 0.4.2

- 修复中文文件整体错色：`--tokens` 输出的 `startIndex` 是 **码点下标**，插件却按 **字节偏移** 使用，
  中文每字 3 字节 → 越往后错位越大（`###` 泛绿、`gh'` 变紫、注释里冒出 string 色都是这个原因）
- 解释器侧改为输出真实 UTF-8 字节偏移（新增「码点 → 字节」映射），f-string 内部子串同样转换
- 多行注释在 `--tokens` 里按行拆分输出，插件不再需要处理跨行 token


## 0.4.1

- 修复颜色错乱：0.4.0 起高亮走 semantic tokens，但只配了 `editor.tokenColorCustomizations`
  （TextMate 通道），语义高亮用的是 `editor.semanticTokenColorCustomizations`。
  两套通道混用、后者未配 → 同一文件里配色不一致
- 补齐语义通道配色（keyword/string/number/comment/doctag/operator/punctuation/
  function/export/type/variable/property/magic），与 TextMate 那套保持一致


## 0.4.0

- **语义高亮**：交给真正的解析器——插件调用 `sigil-cpp --tokens`（ANTLR 词法 + 语法分析），
  把 token 流转成 VS Code semantic tokens。注释/文档注释里的 `when`、`@main` 不会再被当成代码；
  函数调用名、`@导出`、类型注解、魔法名都按语法树里的角色着色
- 解释器新增 `--tokens [文件|stdin]`：输出 `字节偏移 字节长度 类别`，类别为
  keyword/string/number/comment/doctag/operator/punctuation/function/export/type/variable/property/magic
- f-string 在 `--tokens` 里被拆成「字符串片段 + 插值内部（再走一次词法）」
- TextMate 兜底修正：`##` / `###` 块注释改为跨行（原来每行 `$` 结束，下一行会被当代码）
- 未找到解释器时语义高亮自动降级为 TextMate


## 0.3.8

- f-string 插值内部改用与主语言相同的规则着色：函数调用名（`{fib(i)}` 的 `fib`）、
  关键字、类型名、魔法名都与外部代码一致，不再只剩变量色


## 0.3.7

- 支持 `is` 运算：高亮为关键字，悬停说明「x is Number」，补全列表加入 `is`


## 0.3.6

- 类型名跟进语言规范：`String` / `Number` / `Bool` / `Tuple` / `List` / `Dict` / `Void` /
  `Object` / `Class` / `Func`（高亮 + 补全列表）


## 0.3.5

- 片段同步新语义：`class` 模板用 `fun (self, v)` 与 `$str$ = fun (self)`，新增 `method` 片段
- （配套语言改动）方法第一个形参自动接收实例、参数类型注解运行时校验、循环 `else` 保持 Python 语义


## 0.3.4

- f-string（`f'...'` / `rf'...'`）的 `{表达式}` 内部按代码着色：变量 `variable.other`、
  数字/运算符照常，花括号本身用插值标点色；字符串本体仍是翠绿
- 普通字符串里的 `{x}` 不插值、整段保持字符串色；`{{ }}` 为字面花括号
- 新增 `string.quoted.{single,double}.fstring.sigil`、`meta.interpolation.sigil` 配色


## 0.3.3

- 魔法名（`$add$` `$str$` 等）配色改为深紫 `#9C27B0`（原淡紫 `#C586C0`），仍为斜体


## 0.3.2

- 字符串配色改为翠绿 `#50C878`（原暖橙 `#CE9178`）


## 0.3.1

- 字符串改用暖橙 `#CE9178`，与变量（浅蓝 `#9CDCFE`）明显区分；转义符 `#D7BA7D`、`${}` 插值 `#4FC1FF`


## 0.3.0

- 新增运行能力：
  - `Sigil: 运行当前文件`（编辑器标题栏 ▶、右键菜单、资源管理器右键、Ctrl+F5）
  - `Sigil: 运行（带参数）`：输入参数后传给 `when @main(args)`，支持引号
  - `Sigil: 运行选中代码`：把选区写成临时 `.sig` 跑一遍
  - `Sigil: 停止运行`（Shift+F5，先 SIGTERM 再 SIGKILL）
  - `Sigil: 构建解释器`：在仓库里跑 cmake 构建
- 解释器定位顺序：`sigil.interpreterPath` → 工作区 `build/sigil-cpp` → PATH 上的 `sigil-cpp` / `sigil`
- 输出写到「Sigil」输出面板；启动失败时提示并可一键跳转「构建解释器」
- 新增配置：`sigil.interpreterPath`、`sigil.defaultArgs`、`sigil.clearOutputOnRun`
- 运行前若文件未保存会提示「保存并运行」


## 0.2.0

- 修正规则优先级：`declarations` 先于 `keywords`，`let score` / `let Vec` 的变量名拿到 scope
- 新增类型注解（`support.type`）、形参（`variable.parameter`）、基类（`entity.other.inherited-class`）高亮
- 文档注释 tag 改用注释系 scope（`comment.block.documentation.tag`），不再和关键字同色
- 内置默认配色（`contributes.configurationDefaults`）：变量浅蓝、形参浅绿、类型青绿、
  函数调用黄、`@导出` 亮蓝加粗、魔法名紫斜体、标签金、`$`/`@` 符号暗灰
- `*rest` / `**named` 不再单独斜体，与普通形参统一
- 新增具名实参（`f(..., lang: 'zh')`）与字典键高亮
- 修复 `when @名字(...)` 的导出名没有高亮（begin 正则吃掉 `@名字` 却没给 scope）
- 修复 `@print` 因 punctuation 规则先吃掉 `@` 而落到普通函数色
- 新增变量兜底规则，声明处与引用处同色

## 0.1.0

- 首版：`.sig` / `.sigh` 语法高亮、关键字/魔法名/导出/文档内符号补全、悬停说明、代码片段
