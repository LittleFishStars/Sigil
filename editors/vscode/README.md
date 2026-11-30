# Sigil for VS Code

Sigil（符印语）的编辑器支持：**语法高亮** + **智能补全** + **悬停说明** + **代码片段**。

## 功能

| 功能 | 说明 |
| --- | --- |
| 语法高亮 | `.sig` 主语言、`.sigh` 头文件语言两套 TextMate 语法 |
| 补全 | **打字即弹候选**；关键字（18 个带骨架、选中即展开）、37 个魔法名、内置导出（`@print` `@main` …）、本文档定义的 `let/const/fun/class/enum/struct` 名字；`.sigh` 里额外补类型名；输入 `@` / `$` 只给对应类别 |
| 精确 scope | 变量 `variable.other`、形参 `variable.parameter`、类型注解 `support.type`、基类 `entity.other.inherited-class`、调用名 `entity.name.function.call`、魔法名 `variable.language.magic` |
| 悬停 | 关键字 / 魔法名 / 内置导出各一句说明 |
| 片段 | `when` `main` `fun` `class` `enum` `struct` `for` `foreach` `try` `switch` |
| 编辑辅助 | 注释 `#` / `## ##`、括号自动配对、`{}` 缩进、`###` 折叠 |
| 格式化 | `Shift+Alt+F` / 右键「格式化文件」；保存时格式化需在设置里开 `editor.formatOnSave` |
| 运行 | `Ctrl+F5` 跑当前文件、带参数运行、跑选中片段、停止、构建解释器；输出在「Sigil」面板 |

## 安装

```bash
# 方式一：打包后安装
cd editors/vscode
npm install
npm run compile
npx @vscode/vsce package --no-dependencies
code --install-extension sigil-0.5.1.vsix
```

```bash
# 方式二：开发模式（按 F5 打开扩展宿主，Open Folder 选本目录）
cd editors/vscode
npm install && npm run compile
```

## 运行

| 操作 | 入口 |
| --- | --- |
| 运行当前文件 | 编辑器标题栏 ▶ / 右键「运行当前文件」/ 资源管理器右键 / `Ctrl+F5` |
| 运行（带参数） | 右键「运行（带参数）」，空格分隔、支持引号，参数会传给 `when @main(args)` |
| 运行选中代码 | 选中后右键「运行选中代码」（写成临时 `.sig` 跑完即删） |
| 停止 | 标题栏 ■ / `Shift+F5`（先 SIGTERM，2 秒后 SIGKILL） |
| 构建解释器 | 命令面板「Sigil: 构建解释器」，在仓库根跑 `cmake -S src -B build && cmake --build build` |

解释器定位顺序：设置 `sigil.interpreterPath` → 工作区 `build/sigil-cpp` → `PATH` 上的 `sigil-cpp` / `sigil`。
运行前若文件有未保存修改会提示「保存并运行」；输出写到「Sigil」输出面板。

```json
{
  "sigil.interpreterPath": "/home/you/Projects/Sigil/build/sigil-cpp",
  "sigil.defaultArgs": ["--verbose"],
  "sigil.clearOutputOnRun": true
}
```

## 版本与发布

每次改动都递增 `package.json` 的 `version` 并重新打包（`CHANGELOG.md` 记录对应条目）：

| 版本 | 内容 |
| --- | --- |
| 0.5.1 | 修 `switch` 的块排版、冒号前空格、`});` 收尾 |
| 0.5.0 | 格式化：`Shift+Alt+F`，由 `sigil-cpp --format` 解析后重排（幂等、保留注释与空行） |
| 0.4.5 | 输入即弹候选（默认开 quickSuggestions，关闭时自动补偿触发） |
| 0.4.4 | 关键字补全带骨架（18 个可展开片段）+ 排序优先 |
| 0.4.3 | 普通注释压暗（`#5A7050`），文档 tag 仍亮青 |
| 0.4.2 | 修中文文件错色（码点下标 vs 字节偏移），多行注释按行输出 |
| 0.4.1 | 补齐语义通道配色，修掉 TextMate 与 semantic tokens 混用导致的颜色错乱 |
| 0.4.0 | 语义高亮：改由解释器解析出 token 流（注释内不再误高亮），TextMate 作降级 |
| 0.3.8 | f-string 插值内部与外部代码同规则着色（函数名/关键字/类型/魔法名） |
| 0.3.7 | `is` 运算高亮（关键字 + 右侧类型名）与补全 |
| 0.3.6 | 类型名跟进规范：`String`/`Number`/`Bool`/`Tuple`/`List`/`Dict`/`Void`/`Object`/`Class`/`Func` |
| 0.3.5 | 片段跟进「方法第一个形参是 self」；新增 `method` 片段 |
| 0.3.4 | f-string 插值部分单独着色（`{name}` 内按代码高亮） |
| 0.3.3 | 魔法名改深紫 `#9C27B0` |
| 0.3.2 | 字符串改翠绿 `#50C878` |
| 0.3.1 | 字符串改暖橙，与变量区分；转义符与 `${}` 插值单独配色 |
| 0.3.0 | 运行支持：跑文件/带参数/跑选区/停止/构建解释器，输出面板与解释器自动定位 |
| 0.2.0 | 高亮修复一批：规则优先级、类型/形参/基类、内置配色、具名实参、`@名字` 触发器、`$`/`@` 暗化 |
| 0.1.0 | 首版：语法高亮 + 补全 + 悬停 + 片段 |

```bash
npm version patch        # 或 minor / major
npm run compile
npx @vscode/vsce package --no-dependencies
```

## 高亮是怎么来的

不是正则猜的：插件把源码通过 stdin 交给 `sigil-cpp --tokens`，解释器用 **ANTLR 词法 + 语法树**
产出 `字节偏移 字节长度 类别` 的 token 流（类别按语法角色：`export`、`type`、`function`、`variable`、
`magic`、`comment`…），插件再换算成 UTF-16 的行列并注册为 semantic tokens。

好处是注释、文档注释、f-string 插值这类边界由语法决定而不是由正则猜；找不到解释器时自动退回
TextMate 语法（`syntaxes/*.tmLanguage.json`）。

## 开发

```bash
npm install            # typescript + @types/vscode + vscode-textmate + vscode-oniguruma
npm run compile        # 编译 src/extension.ts → out/
node scripts/check-grammar.js   # 用真实分词器校验语法高亮
```

插件通过 `contributes.configurationDefaults` 内置了一套配色（变量 浅蓝、**形参/具名实参 浅绿**、
**字符串 翠绿**、类型与基类 青绿、普通函数调用 黄、`@导出` 亮蓝加粗、魔法名 深紫斜体、
`<标签>` 金、文档注释 tag 青斜体、`$`/`@` 符号本身 暗灰），**用户设置优先**，想改直接覆盖：

```json
"editor.tokenColorCustomizations": {
  "textMateRules": [
    { "scope": "variable.other.sigil", "settings": { "foreground": "#9CDCFE" } },
    { "scope": "variable.parameter.sigil", "settings": { "foreground": "#B5CEA8" } },
    { "scope": "variable.parameter.named.sigil", "settings": { "foreground": "#B5CEA8" } },
    { "scope": "punctuation.definition.literal.sigil", "settings": { "foreground": "#6E7681" } },
    { "scope": "entity.name.function.export.sigil", "settings": { "foreground": "#4FC1FF" } }
  ]
}
```

`scripts/check-grammar.js` 会加载两套 TextMate 语法，对 `examples/hello.sig` 与 `examples/qq.sigh`
分词，并检查关键字/魔法名/字符串/注释/导出等关键 scope 是否命中（当前 53 + 12 个 token）。

## 文件

```
package.json                        插件清单（语言、语法、片段、激活事件）
syntaxes/sigil.tmLanguage.json      主语言高亮
syntaxes/sigil-header.tmLanguage.json 头文件高亮
language-configuration.json         注释/括号/缩进/折叠/词法
snippets/sigil.json                 代码片段
src/extension.ts                    补全 + 悬停
scripts/check-grammar.js            高亮自检
```
