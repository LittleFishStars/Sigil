parser grammar SigilExprParser;

// 表达式本体：运算 + 赋值，原子拆到 atomExpr / declAtom / controlAtom / dataAtom

// —— 表达式 ——
// expr 只管「运算 + 赋值」，其它不依赖 expr 的原子表达式全部拆到 atomExpr 下面：
//   declAtom     声明：let / const / fun / class / enum / struct
//   controlAtom  控制流：if / while / do-while / for / foreach / switch / try / return / break / continue
//   dataAtom     数据与调用：标识符、调用、结构体字面量、import/@导出、各字面量、容器、块、括号
// 所有原子都有值，所以运算符两侧、条件、return……一律写 expr 即可。
expr
	: expr '.' name callArgs?   # Invoke
	| expr '[' ( expr | slice ) ']'       # Select
	// 运算
	| ( OP_BIT_NEG | OP_LOG_NOT ) expr                                  # PrefixOperation
	| expr ( OP_INC | OP_DEC )                                          # PostfixOperation
	| <assoc=right> expr OP_POW expr                                    # InfixPowOperation
	| expr ( OP_MUL | OP_DIV | OP_EDIV | OP_MOD | OP_PMOD ) expr        # InfixMulDivOperation
	| expr ( OP_ADD | OP_SUB ) expr                                     # InfixAddSubOperation
	| expr ( OP_BIT_SL | OP_BIT_SR | OP_BIT_USR ) expr                  # BitShiftOperation
	| expr ( OP_BIT_AND | OP_BIT_OR | OP_BIT_XOR ) expr                 # BitLogicOperation
	| expr ( OP_LOG_LT | OP_LOG_GT | OP_LOG_LE | OP_LOG_GE ) expr       # LogicCompareOperation
	| expr ( OP_LOG_SEQ | OP_LOG_EQ | OP_LOG_NEQ ) expr                 # LogicEqualOperation
	| expr KEY_IN expr                                                  # InOperation
	| expr KEY_IS typeRef                                              # IsOperation
	| expr OP_LOG_AND expr                                              # LogicAndOperation
	| expr OP_LOG_OR expr                                               # LogicOrOperation
	// 赋值
	| <assoc=right> lvalue ( OP_ASSIGN
	                       | OP_ASSIGN_ADD | OP_ASSIGN_SUB | OP_ASSIGN_MUL | OP_ASSIGN_DIV
	                       | OP_ASSIGN_EDIV | OP_ASSIGN_MOD | OP_ASSIGN_PMOD | OP_ASSIGN_POW
	                       | OP_ASSIGN_BIT_AND | OP_ASSIGN_BIT_OR | OP_ASSIGN_BIT_XOR | OP_ASSIGN_BIT_NEG
	                       | OP_ASSIGN_BIT_SL | OP_ASSIGN_BIT_SR | OP_ASSIGN_BIT_USR ) expr   		# AssignOperation
	// 原子
	| atomExpr		# Atom
	;

atomExpr
	: declAtom
	| controlAtom
	| dataAtom
	;

declAtom
	: letExpression         # LetExpr
	| constExpression       # ConstExpr
	| funcExpression        # FuncExpr
	| classExpression       # ClassExpr
	| enumExpression        # EnumExpr
	| structExpression      # StructExpr
	;

controlAtom
	: ifelseExpression      # IfElseExpr
	| throwExpression       # ThrowExpr
	| triggerExpression     # TriggerExpr
	| tryExpression         # TryExpr
	| switchExpression      # SwitchExpr
	| whileExpression       # WhileExpr
	| dowhileExpression     # DoWhileExpr
	| forExpression         # ForExpr
	| foreachExpression     # ForeachExpr
	| returnExpression      # ReturnExpr
	| breakExpression       # BreakExpr
	| continueExpression    # ContinueExpr
	;

dataAtom
	: name																# IdentifierExpr
	| callExpression            									# CallExpr
	| structInit                									# StructInitExpr
	| importExpression          									# ImportExpr
	| exportExpression          									# ExportExpr
	| BOOLEAN          												# BoolExpr
	| NULL                      									# NullExpr
	| ( '+' | '-' )? NUMBER     									# NumberExpr
	| ( STRING | RAW_STRING | FORMAT_STRING | RAW_FORMAT_STRING ) 	# StringExpr
	| block                     # BlockExpr
	| dict                      # DictExpr
	| '(' pair ')'    			# PairExpr
	| tuple                     # TupleExpr
	| list                      # ListExpr
	| paren                     # ParenExpr
	;
