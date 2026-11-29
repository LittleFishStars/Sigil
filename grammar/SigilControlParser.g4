parser grammar SigilControlParser;

// 控制流与触发器：if / try / switch / 四种循环 / return / break / continue / throw / when

whileExpression : labelPrefix? KEY_WHILE expr block ( KEY_ELSE block )? ;							// while 表达式

dowhileExpression : labelPrefix? KEY_DO block KEY_WHILE expr ( KEY_ELSE block )? ;					// do-while 表达式

forExpression : labelPrefix? KEY_FOR expr? ';' expr? ';' expr? block ( KEY_ELSE block )? ;			// for 表达式

foreachExpression : labelPrefix? KEY_FOREACH varList KEY_IN expr block ( KEY_ELSE block )? ;		// foreach 表达式

returnExpression : KEY_RETURN expr ;				// 返回表达式

breakExpression : KEY_BREAK jumpLabel? ;			// break 表达式

continueExpression : KEY_CONTINUE jumpLabel? ;		// continue 表达式

ifelseExpression
	: KEY_IF expr block
	( KEY_ELSE KEY_IF expr block )*
	( KEY_ELSE block )?
	;

tryExpression 
	: KEY_TRY block 
	( KEY_CATCH ( '(' IDENTIFIER ')' )? block )* 
	( KEY_FINALLY block )? 
	;

switchExpression : KEY_SWITCH expr '{' switchClause* '}' ;

switchClause
	: KEY_CASE expr COLON statement*
	| KEY_DEFAULT COLON statement*
	;

throwExpression : KEY_THROW expr ;			// 抛错，值就是错误对象

// 触发器：外部调用 @名字 时执行后面的 block；括号里是形参名（可带类型）
triggerExpression : KEY_WHEN '@' exportName ( '(' ( varList )? ')' )? block ;
