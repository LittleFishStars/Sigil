let E = enum { A = 1, B };
let P = struct { x: int; y: int; };
let p = P [ x -> 1, y -> 2 ];
@print(E.B);
p.x + p.y
