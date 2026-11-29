# Changelog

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
