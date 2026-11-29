when @main(args) { @print('entry, args=' + args); @print('helper(3)=' + helper(3)); 7 };
@print('顶层普通语句不执行');
let helper = fun (x) { x * 2 };
