let Vec = class (Object) {
	let $init$ = fun (self) { self.x = 0 };
};
let t = fun (v: Tuple) { v };
let l = fun (v: List) { v };
let o = fun (v: Object) { v };
let c = fun (v: Class) { v };
let f = fun (v: Func) { v };
let vd = fun (v: Void) { v };
let pf = fun (x) { x };
@print($(1, 2));
@print(t($(1, 2)));
@print(l($[1]));
@print(o(Vec()));
@print(c(Vec));
@print(f(pf));
@print(vd(null));
try { t($[1]); } catch (e) { @print('错误：' + e.message); };
try { l($(1)); } catch (e) { @print('错误：' + e.message); };
try { vd(1); } catch (e) { @print('错误：' + e.message); };
$(1, 2)
