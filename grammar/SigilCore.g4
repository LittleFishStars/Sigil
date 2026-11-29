parser grammar SigilCore;
options { language = TypeScript; tokenVocab = SigilLexer; }

// 组合 parser：本文件只放入口规则，其余按主题分片。规则跨文件按名字解析，import 顺序不影响语义。
import SigilCommonParser, SigilDataParser, SigilDeclParser, SigilControlParser, SigilExprParser;

program : includeStatement* statement* expr? EOF ;		// include 必须在最前面；末尾裸表达式是本程序的值

endStatement : ';' ;

includeStatement : KEY_INCLUDE STRING endStatement ;	// 引入头文件（头文件由另一门语言解析）

statement : expr endStatement ;							// 文档注释在隐藏通道，不参与语法；归属由 AST 构建器决定
