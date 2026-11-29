lexer grammar SigilLexer;
options { language = Cpp; }

// 组合 lexer：本文件只负责装配，所有规则都在分片文件里。
import SigilPunctLexer, SigilOperatorLexer, SigilCommentLexer, SigilLiteralLexer, SigilMagicLexer, SigilKeywordLexer;
