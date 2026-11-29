let Vec = class (Object) {
	let $init$ = fun (self, x) { self.x = x };
};
let ok = fun (n: Number, s: String, v: Vec, d: Dict = ${a: 1}) { n + d.a };
let upper = fun (s: String) { s };
@print(ok(1, 'a', Vec(2)));
@print(ok(1, 'a', Vec(2), ${a: 5}));
@print(upper('大小写不敏感'));
try { ok('x', 'a', Vec(2)); } catch (e) { @print('类型错误：' + e.message); };
try { ok(1, 'a', 'not a vec'); } catch (e) { @print('类型错误：' + e.message); };
try { let bad = fun (x: Nope) { x }; bad(1); } catch (e) { @print('类型错误：' + e.message); };
ok(1, 'a', Vec(2))
