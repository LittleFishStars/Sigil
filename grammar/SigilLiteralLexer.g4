lexer grammar SigilLiteralLexer;

// 数字
fragment DIGITS : [0-9_]+ ;
fragment BIN    : [01_]+ ;
fragment OCT    : [0-7_]+ ;
fragment HEX    : [0-9a-fA-F_]+ ;

// 小数点后必须有数字：`0..2` 里的 `0.` 不能被吃成浮点（否则区间切片的 .. 失效，
// 整个 when 块会在解析错误恢复中被静默跳过）
fragment DECIMAL
    : DIGITS ( '.' DIGITS )?
    | '.' DIGITS
    ;
fragment PREFIXED
    : '0' [bB] ( BIN ( '.' BIN? )? | '.' BIN )
    | '0' [oO] ( OCT ( '.' OCT? )? | '.' OCT )
    | '0' [xX] ( HEX ( '.' HEX? )? | '.' HEX )
    ;
NUMBER
    : DECIMAL  ( [eE] [+-]? DIGITS )?
    | PREFIXED ( [pP] [+-]? DIGITS )?
    ;


// 字符串
// 前缀只有四种合法组合：r（原始，不处理转义）、f（插值，${表达式} 由解释器二次解析）、
// rf / fr（两者兼任）。前缀与引号之间不能有空格。
fragment ESCAPE : '\\' ( '\'' | '"' | '`' | '\\' | 'n' | 't' ) ;
fragment BODY_S : '\'' ( ESCAPE | ~[\r\n'] )*? '\'' ;
fragment BODY_D : '"'  ( ESCAPE | ~[\r\n"] )*? '"' ;
fragment BODY_B : '`'  ( ESCAPE | ~[`] )*? '`' ;
fragment BODY  : BODY_S | BODY_D | BODY_B ;

STRING            : BODY ;
RAW_STRING        : 'r' BODY ;
FORMAT_STRING     : 'f' BODY ;
RAW_FORMAT_STRING : ( 'rf' | 'fr' ) BODY ;

STRING_UNCLOSED : ( 'rf' | 'fr' | 'r' | 'f' )? ( '\'' ~[']* | '"' ~["]* | '`' ~[`]* ) EOF ;


// 其他
BOOLEAN : 'true' | 'false' ;
NULL    : 'null' ;
