let f = fun (a, b = 10, *rest, **named) { a + b };
@print(f(1));
@print(f(1, b: 2));
@print(f(1, 2, 3, 4));
f(1)
