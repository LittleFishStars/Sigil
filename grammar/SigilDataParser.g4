parser grammar SigilDataParser;

// 数据与调用：程序段、容器字面量、实参表、调用、@导出、import、结构体字面量

block : '{' statement* expr? '}' ;			// 程序段：自带作用域，末尾裸表达式是它的值

list : '$' '[' (expr ',')* expr? ']' ;		// 列表 $[a, b, c]

dict : '$' '{' (pair ',')* pair? '}' ;		// 字典 ${k: v, ...}

tuple : '$' '(' (expr ',')* expr? ')' ;		// 元组 $(a)、$(a, b, c)，含一元组

paren : '(' expr ')' ;						// 括号分组 (x)

structInit : IDENTIFIER '[' ( structFieldInit ',' )* structFieldInit? ']' ;

structFieldInit : IDENTIFIER '->' expr ;	// 字段 值：x -> 1

// 实参：统一列表，逐个区分位置/命名。
// 之前的 `posArgs? namedArgs?` 有歧义：`target = text` 这种命名实参会被 posArgs 的
// 赋值表达式抢先吃掉（IDENTIFIER '=' 也是合法 expr），求值时变成给未声明变量赋值。
// 现在每个实参先尝试 `IDENTIFIER ':'`（命名），不匹配再当普通表达式。
callArgs : '(' ( argItem ( ',' argItem )* ','? )? ')' ;

// 命名实参两种写法都收：`名字: 值`（文档标准）与 `名字 = 值`（直觉写法，兼容）。
// '=' 分支必须写在裸 expr 之前：否则 'name = value' 会被 expr 的赋值表达式吃掉，
// 求值时变成给未声明变量赋值（用户脚本踩过的坑）。
argItem  : IDENTIFIER ':' expr		# NamedArgItem
         | IDENTIFIER '=' expr		# NamedAssignArgItem
         | expr			# PosArgItem
         ;

callExpression : IDENTIFIER callArgs ;			// 函数调用表达式

importExpression : KEY_IMPORT STRING ;	// 导入并返回被导入程序末尾表达式的值

// 对外接口
exportExpression
	: '@' exportName callArgs?		// @名字 或 @名字(参数...)，实参同样支持 名字: 值
	;

exportName : IDENTIFIER ( '.' IDENTIFIER )*	;
