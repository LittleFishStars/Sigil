parser grammar SigilCommonParser;

// 通用小规则：变量、层标签、类型名、字面量、可写目标、键值对、切片

var : name ( ':' typeRef )? ;	// 变量声明：名字: 类型

varList : var (',' var)* ;

labelPrefix : '<' IDENTIFIER '>' ;				// 层标签：<名字> 贴在循环前面，给这一层起名

jumpLabel : '<' ( IDENTIFIER | NUMBER ) '>' ;	// 跳转目标：<名字> 或 <数字>（数字从 0 起，0 = 最内层）

pair : expr ':' expr ;						// 字典里的一项（键: 值）

slice : expr? ( DOTDOT | ':' ) expr? ( ':' expr? )? ;

// —— 形状分类规则（只给受限位置用）——
literal     : ( '+' | '-' )? NUMBER | STRING | RAW_STRING | FORMAT_STRING | RAW_FORMAT_STRING | BOOLEAN | NULL ;

typeRef     : IDENTIFIER ( '.' IDENTIFIER )* ;

lvalue      : name ( '.' name | '[' expr ']' )* ;

// —— 名字：普通标识符或固定的魔法名 ——
name      : IDENTIFIER | magicName ;
magicName
	: MAGIC_ADD | MAGIC_SUB | MAGIC_MUL | MAGIC_DIV
	| MAGIC_IDIV | MAGIC_MOD | MAGIC_PMOD | MAGIC_POW
	| MAGIC_BAND | MAGIC_BOR | MAGIC_BXOR | MAGIC_BNOT
	| MAGIC_SHL | MAGIC_SHR | MAGIC_USHR | MAGIC_NEG
	| MAGIC_NOT | MAGIC_AND | MAGIC_OR | MAGIC_EQ
	| MAGIC_SEQ | MAGIC_NE | MAGIC_LT | MAGIC_LE
	| MAGIC_GT | MAGIC_GE | MAGIC_CONTAINS | MAGIC_GETITEM
	| MAGIC_SETITEM | MAGIC_LEN | MAGIC_CALL | MAGIC_ITER
	| MAGIC_NEXT | MAGIC_STR | MAGIC_BOOL | MAGIC_HASH
	| MAGIC_INIT
	;
