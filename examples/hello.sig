### :brief Sigil 能力总览样例
:note 这份文件用来做语法冒烟测试，能被 ParseMain 直接解析
###

include 'qq.sigh';
# 一切皆表达式：if 取值、块取值
let score = 82;
let label = if score > 60 {
    'pass'
} else {
    'fail'
};
# 函数：类型注解、默认值、命名实参、两种不定长形参
let greet = fun (name: String = '世界', *rest, **named) {
    f'你好，{name}'
};
@print(greet('Sigil', 1, 2, lang: 'zh'));
# 类 + 魔法名重载
let Vec = class (Object) {
    let $init$ = fun (self, v) {
        self.x = v
    };
    let $add$ = fun (self, o) {
        Vec(self.x + o.x)
    };
    let $eq$ = fun (self, o) {
        self.x == o.x
    };
    let $str$ = fun (self) {
        f'Vec({self.x})'
    };
};
# 容器与解构
let a, b = $[1, 2];
let config = ${a: 1, b: 2};
let tuple = $(1, 'two', true);
# 循环（含 Python 风格 else：没被 break 才执行，以及层标签）
<outer> for let i = 0; i < 3; i++ {
    foreach v in $[1, 2] {
        if v == 2 {
            continue <outer>;
        };
    };
} else {
    @print('循环正常结束');
};
# 触发器：宿主事件进来时执行
when @message(from, text) {
    @reply(text);
};
# 错误处理
try {
    if score < 0 {
        throw $['score', score];
    };
} catch (e) {
    @print(e);
} finally {
    @log('done');
};

label;

let x = 2;

@print(switch x {
    case 1: 'one';
    case 2: 'two';
    default: 'other';
});
