# Sigil for VS Code

Sigil（符印语）的编辑器支持：**语法高亮** + **智能补全** + **悬停说明** + **代码片段**。

## 功能

| 功能 | 说明 |
| --- | --- |
| 语法高亮 | `.sig` 主语言、`.sigh` 头文件语言两套 TextMate 语法 |
| 补全 | 关键字、37 个魔法名（`$add$` 等）、内置导出（`@print` `@main` …）、本文档定义的 `let/const/fun/class/enum/struct` 名字；`.sigh` 里额外补类型名 |
| 精确 scope | 变量 `variable.other`、形参 `variable.parameter`、类型注解 `support.type`、基类 `entity.other.inherited-class`、调用名 `entity.name.function.call`、魔法名 `variable.language.magic` |
| 悬停 | 关键字 / 魔法名 / 内置导出各一句说明 |
| 片段 | `when` `main` `fun` `class` `enum` `struct` `for` `foreach` `try` `switch` |
| 编辑辅助 | 注释 `#` / `## ##`、括号自动配对、`{}` 缩进、`###` 折叠 |

## 安装

```bash
# 方式一：打包后安装
cd editors/vscode
npm install
npm run compile
npx @vscode/vsce package --no-dependencies
code --install-extension sigil-0.2.0.vsix
```

```bash
# 方式二：开发模式（按 F5 打开扩展宿主，Open Folder 选本目录）
cd editors/vscode
npm install && npm run compile
```

## 版本与发布

每次改动都递增 `package.json` 的 `version` 并重新打包（`CHANGELOG.md` 记录对应条目）：

| 版本 | 内容 |
| --- | --- |
| 0.2.0 | 高亮修复一批：规则优先级、类型/形参/基类、内置配色、具名实参、`@名字` 触发器、`$`/`@` 暗化 |
| 0.1.0 | 首版：语法高亮 + 补全 + 悬停 + 片段 |

```bash
npm version patch        # 或 minor / major
npm run compile
npx @vscode/vsce package --no-dependencies
```

## 开发

```bash
npm install            # typescript + @types/vscode + vscode-textmate + vscode-oniguruma
npm run compile        # 编译 src/extension.ts → out/
node scripts/check-grammar.js   # 用真实分词器校验语法高亮
```

插件通过 `contributes.configurationDefaults` 内置了一套配色（变量 浅蓝、**形参/具名实参 浅绿**、类型与基类 青绿、
普通函数调用 黄、`@导出` 亮蓝加粗、魔法名 紫斜体、`<标签>` 金、文档注释 tag 青斜体、
`$`/`@` 符号本身 暗灰），**用户设置优先**，想改直接覆盖：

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
