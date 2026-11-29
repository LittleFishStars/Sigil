let total = 0;
for let i = 0; i < 5; i++ { total += i };
let n = 0;
foreach v in $[1, 2, 3] { if v == 2 { continue; }; n += v; };
let lab = if total > 5 { 'big' } else { 'small' };
@print(lab);
@print(n);
total
