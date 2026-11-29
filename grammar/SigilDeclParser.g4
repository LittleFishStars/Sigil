parser grammar SigilDeclParser;

// 声明：形参表、枚举、结构体、let / const / fun / class

// 形参分四段，顺序固定：必需 → 带默认值 → *位置收集 → **命名收集
// '*' / '**' 复用乘号与幂号 token：形参位置没有左操作数，不会歧义
argList : '(' argReqs? argOpts? argRest? ')' ;

argReqs : requiredParam ( ',' requiredParam )* ;

argOpts : ','? optionalParam ( ',' optionalParam )* ;

argRest : ','? starParam ( ','? namedRestParam )? | ','? namedRestParam ;

starParam : '*' var ;

namedRestParam : '**' var ;

requiredParam : var ;

optionalParam : var '=' expr ;
		// *rest 收多余位置实参；**named 收多余命名实参，两者可同时出现，* 在前

enumItem : IDENTIFIER ( '=' expr )? ;

enumExpression : KEY_ENUM '{' (enumItem ',')* enumItem? '}' ;

structExpression : KEY_STRUCT '{' ( var endStatement )* '}' ;

letExpression : KEY_LET varList ( '=' expr (',' expr)* )? ;				// 变量声明，可只声明不赋值

constExpression : KEY_CONST varList '=' expr (',' expr)* ;				// 常量声明，必须初始化

funcExpression : labelPrefix? KEY_FUN argList ( ':' typeRef )? block ;				// 函数表达式

classExpression : KEY_CLASS argList ( ':' typeRef (',' typeRef)* )? block ;	// 类表达式
