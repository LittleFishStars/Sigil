let Base = class (Object) {
	let hello = fun (self) { 'base' };
	let $str$ = fun (self) { 'Base!' };
};
let Sub = class (Base) { };
@print((Sub()).hello());
@print(Sub());
let Mix = class (Base, Object) { };
@print((Mix()).hello());
(Sub()).hello()
