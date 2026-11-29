lexer grammar SigilCommentLexer;

// 三种注释： # 行注释 / ## 块注释 / ### 文档注释。
// 文档注释用 lexical mode 把 :tag 切成独立 token，整体走隐藏通道——
// parser 不消费它，所以贴错位置也不会报错，归属由 AST 构建器按「紧贴语句前」判断。

LINE_COMMENT  : '#' ( ~[#\r\n] ~[\r\n]* )? -> channel(HIDDEN) ;
BLOCK_COMMENT : '##' ~'#' .*? '##' -> channel(HIDDEN) ;
// 未闭合的块注释：内容里不可能再出现 ## ，所以能一直匹配到文件末尾当注释吞掉
BLOCK_COMMENT_UNCLOSED : '##' ( ~'#' | '#' ~'#' )* '#'? EOF -> channel(HIDDEN) ;
DOC_OPEN : '###' -> pushMode(DOC_MODE), channel(HIDDEN) ;

// 文档注释内部
mode DOC_MODE;

DOC_CLOSE : '###' -> popMode, channel(HIDDEN) ;

// 文档注释里以 : 开头的特殊标识符
DOC_BRIEF      : ':' 'brief' -> channel(HIDDEN) ;
DOC_PARAM      : ':' 'param' -> channel(HIDDEN) ;
DOC_RETURN     : ':' 'return' -> channel(HIDDEN) ;
DOC_THROWS     : ':' 'throws' -> channel(HIDDEN) ;
DOC_EXAMPLE    : ':' 'example' -> channel(HIDDEN) ;
DOC_NOTE       : ':' 'note' -> channel(HIDDEN) ;
DOC_SEE        : ':' 'see' -> channel(HIDDEN) ;
DOC_AUTHOR     : ':' 'author' -> channel(HIDDEN) ;
DOC_SINCE      : ':' 'since' -> channel(HIDDEN) ;
DOC_TODO       : ':' 'todo' -> channel(HIDDEN) ;
DOC_TYPE       : ':' 'type' -> channel(HIDDEN) ;
DOC_DEPRECATED : ':' 'deprecated' -> channel(HIDDEN) ;
// 没登记过的 :tag 也能写，parser 里归到 DOC_TAG_OTHER
DOC_TAG_OTHER  : ':' [\p{Letter}_] [\p{Letter}_0-9]* -> channel(HIDDEN) ;

// 普通文本：不含 # 与 :（: 只在后面不是字母时算文本，例如 12:30）；'#' 只在后面不是 # 时算文本
DOC_TEXT : ( ~[#:\r\n] | ':' ~[\p{Letter}_] | '#' ~'#' )+ -> channel(HIDDEN) ;
DOC_EOL  : [\r\n]+ -> channel(HIDDEN) ;
DOC_WS   : [ \t]+ -> skip ;
