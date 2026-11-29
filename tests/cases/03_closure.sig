let counter = fun () {
	let n = 0;
	fun () { n += 1; n }
};
let c = counter();
@print(c());
@print(c());
c()
