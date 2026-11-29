let Vec = class (Object) {
	let $init$ = fun (v) { x = v };
	let $add$ = fun (o) { Vec(x + o.x) };
	let $str$ = fun () { 'Vec(' + x + ')' };
};
let a = Vec(1);
let b = Vec(2);
@print(a + b);
@print((a + b).x);
a
