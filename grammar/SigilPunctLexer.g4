lexer grammar SigilPunctLexer;

// 括号与标点。parser 里直接写 ';' '(' 这类符号，这里只负责把它们产出成 token
// （parser grammar 是分开的，字面量必须能对应到 lexer 里某个 token，规则名本身不影响 parser）。
BRACE_SL  : '(' ;
BRACE_SR  : ')' ;
BRACE_ML  : '[' ;
BRACE_MR  : ']' ;
BRACE_LL  : '{' ;
BRACE_LR  : '}' ;

SEMI     : ';' ;
COMMA    : ',' ;
COLON    : ':' ;
DOLLAR   : '$' ;
AT       : '@' ;
DOTDOT   : '..' ;   // 区间切片（l[0..2]）
DOT      : '.' ;
ARROW    : '->' ;
