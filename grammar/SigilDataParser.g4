parser grammar SigilDataParser;

// 数据与调用：程序段、容器字面量、实参表、调用、@导出、import、结构体字面量

block : '{' statement* expr? '}' ;			// 程序段：自带作用域，末尾裸表达式是它的值

list : '$' '[' (expr ',')* expr? ']' ;		// 列表 $[a, b, c]

dict : '$' '{' (pair ',')* pair? '}' ;		// 字典 ${k: v, ...}

tuple : '$' '(' (expr ',')* expr? ')' ;		// 元组 $(a)、$(a, b, c)，含一元组

paren : '(' expr ')' ;						// 括号分组 (x)

structInit : IDENTIFIER '[' ( structFieldInit ',' )* structFieldInit? ']' ;

structFieldInit : IDENTIFIER '->' expr ;	// 字段 值：x -> 1

// 实参：位置实参只能在命名实参前，顺序固定
callArgs : '(' posArgs? namedArgs? ')' ;

posArgs : expr ( ',' expr )* ;

namedArgs : ','? namedArg ( ',' namedArg )* ;

namedArg : IDENTIFIER ':' expr ;

callExpression : IDENTIFIER callArgs ;			// 函数调用表达式

importExpression : KEY_IMPORT STRING ;	// 导入并返回被导入程序末尾表达式的值

// 对外接口
exportExpression
	: '@' exportName callArgs?		// @名字 或 @名字(参数...)，实参同样支持 名字: 值
	;

exportName : IDENTIFIER ( '.' IDENTIFIER )*	;
