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
for let i = 0; i < 10; i++ { @print(f'fib({i}) = {fib(i)}'); };
fib(25)
