// 头文件语言：一门**独立的小语言**，与主语言（SigilCore + SigilLexer）完全隔离——
// 自己的词法、自己的 parser、自己的入口，不 import 任何主语言规则，主语言也不 import 它。
//
// 两者唯一的联系在主语言那边：脚本头部的 `include 'qq.sigh';` 是主语言的语句，
// 解释器读到它再用本语言的 parser 去解析那个文件。
//
// 语法（一个文件有三样东西）：
//   #qq                                              ← 命名空间声明，必须是第一行可见内容
//   @send(scope: str, text: str) -> bool;            ← 导出声明，可多条
//   @now() -> int;
//   ~@get_message(text: str) -> ...;                 ← 触发器声明（~ 前缀），可多条
//
// 说明：
//   · 命名空间可点分（#qq.send），也可写成 `#qq;`
//   · 声明里的名字可写全名（@qq.send）也可只写名字（@send，按命名空间补全）——补全规则留给实现层
//   · 参数名必填、类型可选；类型名是自由标识符、可点分（qq.Message），语法层不校验类型体系
//   · 触发器声明用 `~@` 前缀，声明宿主会投递的事件名与参数形状；返回类型可省
//
// 因为隔离，这里的注释语法可以单独定义，与主语言不同：
//   · 行注释     // ...
//   · 块注释     /* ... */
//   · 文档注释   ///（每行前缀，紧贴声明上一行起）；行内用 :name text 给参数加解释：
//       /// 发送一条消息
//       /// :target 发送目标，群 g:123 / 私聊 p:456
//       /// :text 消息内容
//       @send(target: str, text: str) -> null;
//     归属规则：文档注释块紧贴的那条声明；归属由实现层（编辑器/文档工具）处理。
// `#` 在本语言里只用于命名空间声明，不再兼作注释。
grammar SigilHeader;
options { language = Cpp; }

// —— 语法 ——
header : namespaceDecl declaration* EOF ;

namespaceDecl : NS ;								// #qq  或  #qq.send

declaration
	: exportDecl
	| triggerDecl
	;

exportDecl  : '@' qualifiedName '(' ( param ( ',' param )* )? ')' ( '->' typeRef )? ';' ;
triggerDecl : '~' '@' qualifiedName '(' ( param ( ',' param )* )? ')' ( '->' typeRef )? ';' ;

param   : IDENTIFIER ( ':' typeRef )? ;				// 参数名必填，类型可选
qualifiedName : IDENTIFIER ( '.' IDENTIFIER )* ;		// 可点分：qq.send
typeRef : IDENTIFIER ( '.' IDENTIFIER )* ;			// 可点分：qq.Message

// —— 词法 ——
// 标点不做具名 token，parser 里直接写 '(', ')', '@', '->' 等符号即可（combined grammar 会生成隐式 token）。
// 命名空间必须独占一行（或后接 ;），这样它不会和别的东西混在一起
NS : '#' [A-Za-z_] [A-Za-z_0-9]* ( '.' [A-Za-z_0-9]+ )* ( '\r'? '\n' | ';' | EOF ) ;

// 注释（都进隐藏通道：parser 不看，但工具仍能读到文档注释）
LINE_COMMENT  : '//' ~[/\r\n] ~[\r\n]* -> channel(HIDDEN) ;   // '/' 开头不算行注释（避免吃掉 ///）
DOC_LINE      : '///' ~[\r\n]* ( '\r'? '\n' | EOF ) -> channel(HIDDEN) ;  // 文档注释：整行一条
BLOCK_COMMENT : '/*' .*? '*/' -> channel(HIDDEN) ;
DOC_COMMENT   : '\'\'\'' .*? '\'\'\'' -> channel(HIDDEN) ;


IDENTIFIER : [_\p{Letter}]+ [\p{Letter}_0-9]* ;
WS         : [ \t\r\n]+ -> skip ;
