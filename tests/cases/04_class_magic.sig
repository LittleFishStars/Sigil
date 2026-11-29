let Vec = class (Object) {
	let $init$ = fun (self, v) { self.x = v };
	let $add$ = fun (self, o) { Vec(self.x + o.x) };
	let $str$ = fun (self) { 'Vec(' + self.x + ')' };
};
let a = Vec(1);
let b = Vec(2);
@print(a + b);
@print((a + b).x);
a
