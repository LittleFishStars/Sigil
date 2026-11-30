@print(2 ** 100);
@print(2 ** 200);
@print(99999999999999999999 + 1);
@print(-7 // 2);
@print(-7 % 3);
@print(7 / 2);
@print(0xFF + 0b1010 + 0o17);
let memo = ${};
let fib = fun (n: Number): Number {
    if n < 2 { n } else {
        if memo[n] != null { memo[n] } else {
            let v = fib(n - 1) + fib(n - 2);
            memo[n] = v;
            v
        }
    }
};
@print(fib(100));
@print(10 ** 30 is Number);
fib(100)
