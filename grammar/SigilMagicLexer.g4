lexer grammar SigilMagicLexer;

// 魔法名：可重载的内容是**固定的一批**，每个都是一个独立 token。
// 写成 $名字$（两侧 $ 紧贴名字），名单外的 $foo$ 不会被识别成名字 —— 直接语法错误。
//
// 算术        $add$  $sub$  $mul$  $div$  $idiv$  $mod$  $pmod$  $pow$
// 位运算      $band$ $bor$  $bxor$ $bnot$ $shl$   $shr$   $ushr$
// 一元/逻辑   $neg$  $not$  $and$  $or$
// 比较        $eq$   $seq$  $ne$   $lt$   $le$    $gt$   $ge$
// 成员/下标   $contains$ $getitem$ $setitem$ $len$ $call$
// 迭代/转换   $iter$ $next$ $str$  $bool$ $hash$
// 构造        $init$

MAGIC_ADD      : '$add$' ;
MAGIC_SUB      : '$sub$' ;
MAGIC_MUL      : '$mul$' ;
MAGIC_DIV      : '$div$' ;
MAGIC_IDIV     : '$idiv$' ;
MAGIC_MOD      : '$mod$' ;
MAGIC_PMOD     : '$pmod$' ;
MAGIC_POW      : '$pow$' ;

MAGIC_BAND     : '$band$' ;
MAGIC_BOR      : '$bor$' ;
MAGIC_BXOR     : '$bxor$' ;
MAGIC_BNOT     : '$bnot$' ;
MAGIC_SHL      : '$shl$' ;
MAGIC_SHR      : '$shr$' ;
MAGIC_USHR     : '$ushr$' ;

MAGIC_NEG      : '$neg$' ;
MAGIC_NOT      : '$not$' ;
MAGIC_AND      : '$and$' ;
MAGIC_OR       : '$or$' ;

MAGIC_EQ       : '$eq$' ;
MAGIC_SEQ      : '$seq$' ;
MAGIC_NE       : '$ne$' ;
MAGIC_LT       : '$lt$' ;
MAGIC_LE       : '$le$' ;
MAGIC_GT       : '$gt$' ;
MAGIC_GE       : '$ge$' ;

MAGIC_CONTAINS : '$contains$' ;
MAGIC_GETITEM  : '$getitem$' ;
MAGIC_SETITEM  : '$setitem$' ;
MAGIC_LEN      : '$len$' ;
MAGIC_CALL     : '$call$' ;

MAGIC_ITER     : '$iter$' ;
MAGIC_NEXT     : '$next$' ;
MAGIC_STR      : '$str$' ;
MAGIC_BOOL     : '$bool$' ;
MAGIC_HASH     : '$hash$' ;

MAGIC_INIT     : '$init$' ;
