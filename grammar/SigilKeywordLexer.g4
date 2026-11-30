lexer grammar SigilKeywordLexer;

KEY_LET     : 'let' ;
KEY_FUN     : 'fun' ;
KEY_RETURN  : 'return' ;
KEY_CLASS   : 'class' ;
KEY_IF      : 'if' ;
KEY_ELSE    : 'else' ;
KEY_DO      : 'do' ;
KEY_WHILE   : 'while' ;
KEY_FOR     : 'for' ;
KEY_FOREACH : 'foreach' ;
KEY_IN      : 'in' ;
KEY_IS      : 'is' ;
KEY_BREAK   : 'break' ;
KEY_CONTINUE: 'continue' ;
KEY_CONST   : 'const' ;
KEY_SWITCH  : 'switch' ;
KEY_CASE    : 'case' ;
KEY_DEFAULT : 'default' ;
KEY_TRY     : 'try' ;
KEY_CATCH   : 'catch' ;
KEY_FINALLY : 'finally' ;
KEY_IMPORT  : 'import' ;
KEY_INCLUDE : 'include' ;
KEY_ENUM    : 'enum' ;
KEY_STRUCT  : 'struct' ;
KEY_THROW   : 'throw' ;
KEY_WHEN    : 'when' ;


IDENTIFIER : [_\p{Letter}]+ [\p{Letter}_0-9]* ;
WS : [ \t\r\n]+ -> channel(HIDDEN) ;
