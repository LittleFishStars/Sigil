import test from "node:test";
import assert from "node:assert/strict";
import { Interpreter, createDemoHost } from "../dist/index.js";

/** 跑一段源码，返回 { value, out } */
function runSrc(src) {
	const lines = [];
	const host = createDemoHost({ out: (l) => lines.push(l) });
	const vm = new Interpreter(host);
	const value = vm.run(src, "<test>");
	return { value: value.str(), out: lines, vm, host };
}

test("算术与优先级", () => {
	assert.equal(runSrc("1 + 2 * 3").value, "7");
	assert.equal(runSrc("2 ** 10").value, "1024");
	assert.equal(runSrc("7 // 2").value, "3");
	assert.equal(runSrc("-7 % 3").value, "2");
	assert.equal(runSrc("1 << 4 | 1").value, "17");
});

test("字符串与容器", () => {
	assert.equal(runSrc("'a' + 'b'").value, "ab");
	assert.equal(runSrc("$[1, 2, 3][1]").value, "2");
	assert.equal(runSrc("$[1, 2, 3][1:]").value, "[2, 3]");
	assert.equal(runSrc("${a: 1}.a").value, "1");
	assert.equal(runSrc("'k' in ${k: 1}").value, "true");
});

test("变量、解构与复合赋值", () => {
	assert.equal(runSrc("let a, b = $[1, 2]; a + b").value, "3");
	assert.equal(runSrc("let x = 1; x += 41; x").value, "42");
	assert.equal(runSrc("let x = 5; x++; x").value, "6");
});

test("函数：默认值 / 命名实参 / 两种 rest", () => {
	const src = `
		let f = fun (a, b = 10, *rest, **named) { a + b };
		f(1)
	`;
	assert.equal(runSrc(src).value, "11");
	assert.equal(runSrc("let f = fun (a, b = 10) { a + b }; f(1, b: 2)").value, "3");
	assert.equal(runSrc("let f = fun (*rest) { rest[0] + rest[1] }; f(1, 2)").value, "3");
});

test("闭包", () => {
	const src = `
		let counter = fun () {
			let n = 0;
			fun () { n += 1; n }
		};
		let c = counter();
		c(); c()
	`;
	assert.equal(runSrc(src).value, "2");
});

test("类与魔法名", () => {
	const src = `
		let Vec = class (Object) {
			let $init$ = fun (v) { x = v };
			let $add$ = fun (o) { Vec(x + o.x) };
			let $eq$ = fun (o) { x == o.x };
			let $str$ = fun () { 'Vec(' + x + ')' };
		};
		let a = Vec(1);
		let b = Vec(2);
		(a + b).x
	`;
	assert.equal(runSrc(src).value, "3");
	assert.equal(runSrc(`${src}; (a + b) == Vec(3)`).value, "true");
	assert.equal(runSrc(`${src}; a == Vec(1)`).value, "true");
});

test("枚举与结构体", () => {
	assert.equal(runSrc("let E = enum { A = 1, B }; E.B").value, "2");
	const src = `
		let P = struct { x: int; y: int; };
		let p = P [ x -> 1, y -> 2 ];
		p.x + p.y
	`;
	assert.equal(runSrc(src).value, "3");
});

test("控制流：if 取值 / 循环 / 标签 / else", () => {
	assert.equal(runSrc("if 1 > 0 { 'yes' } else { 'no' }").value, "yes");
	const src = `
		let total = 0;
		for let i = 0; i < 5; i++ { total += i };
		total
	`;
	assert.equal(runSrc(src).value, "10");
	const src2 = `
		let n = 0;
		foreach v in $[1, 2, 3] { if v == 2 { continue; }; n += v; };
		n
	`;
	assert.equal(runSrc(src2).value, "4");
});

test("try / throw / catch", () => {
	const src = `
		let caught = '';
		try { throw 'boom'; } catch (e) { caught = e.message; };
		caught
	`;
	assert.equal(runSrc(src).value, "boom");
	const src2 = `
		let out = '';
		try { out += 'a'; } finally { out += 'b'; };
		out
	`;
	assert.equal(runSrc(src2).value, "ab");
});

test("switch", () => {
	const src = `
		let x = 2;
		switch x { case 1: 'one'; case 2: 'two'; default: 'other'; }
	`;
	assert.equal(runSrc(src).value, "two");
});

test("宿主导出与触发器", () => {
	const { out, host } = runSrc("when @message(from, text) { @reply(text); }");
	assert.equal(out.length, 0);
	host.fire("message", [vm_str("alice"), vm_str("hi")]);
	assert.deepEqual(out, ["[reply] hi"]);
});

test("缺少宿主导出 → host 错误", () => {
	assert.throws(() => runSrc("@nope(1)"), (e) => e.kind === "host");
});

// 小工具：造一个字符串值给 host.fire 用
import { StringValue } from "../dist/index.js";
function vm_str(s) {
	return new StringValue(s);
}
