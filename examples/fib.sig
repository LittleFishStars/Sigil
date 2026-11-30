### :brief 斐波那契数列示例
:note 演示 when @main 入口、记忆化递归、f-string、类型注解与字典
###

# 记忆表：n → fib(n)
let memo = ${};

# 递归 + 记忆化；返回类型写成 Number
let fib = fun (n: Number): Number {
    if n < 2 {
        n
    } else {
        if memo[n] != null {
            memo[n]
        } else {
            let v = fib(n - 1) + fib(n - 2);
            memo[n] = v;
            v
        }
    }
};

# 程序入口：有 @main 时脚本不再顺序执行，只跑声明再跑它
when @main(args) {
    @print(f'运行参数：{args}');
    for let i = 0; i < 15; i++ {
        @print(f'fib({i}) = {fib(i)}');
    };
    @print(f'fib(1000) = {fib(1000)}（记忆化，很快）');
    fib(1000)
}
