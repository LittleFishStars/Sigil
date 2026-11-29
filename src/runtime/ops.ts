/**
 * 运算符与内建操作。规则：先查左操作数的魔法名（$add$ / $eq$ / …），查不到再走内建实现。
 * 这样用户类只要实现魔法方法就能接管任意运算符。
 */
import { SigilThrow } from "./errors.js";
import {
	BoundMethod,
	DictValue,
	InstanceValue,
	ListValue,
	NULL,
	NumberValue,
	NativeFunction,
	SigilValue,
	StringValue,
	TupleValue,
	bool,
	num,
} from "./values.js";

const MAGIC: Record<string, string> = {
	"+": "$add$",
	"-": "$sub$",
	"*": "$mul$",
	"/": "$div$",
	"//": "$idiv$",
	"%": "$mod$",
	"%%": "$pmod$",
	"**": "$pow$",
	"&": "$band$",
	"|": "$bor$",
	"^": "$bxor$",
	"<<": "$shl$",
	">>": "$shr$",
	">>>": "$ushr$",
	"==": "$eq$",
	"===": "$seq$",
	"!=": "$ne$",
	"<": "$lt$",
	"<=": "$le$",
	">": "$gt$",
	">=": "$ge$",
	"&&": "$and$",
	"||": "$or$",
	in: "$contains$",
};

function magicOf(v: SigilValue, name: string): SigilValue | undefined {
	const found = v.getAttr(name);
	return found;
}

function callMagic(fn: SigilValue, args: SigilValue[]): SigilValue {
	if (!fn.callable) throw new SigilThrow(`魔法方法不可调用：${fn.repr()}`);
	return fn.call(args, new Map());
}

function needNumber(v: SigilValue, op: string): number {
	if (v instanceof NumberValue) return v.value;
	throw new SigilThrow(`运算符 ${op} 需要数字，得到 ${v.typeName}`, "type");
}

export function binary(op: string, a: SigilValue, b: SigilValue): SigilValue {
	const magic = MAGIC[op];
	// $contains$ 派发在右操作数上（k in x）
	if (magic && op === "in") {
		const fn = magicOf(b, magic);
		if (fn) return callMagic(fn, [a]);
	} else if (magic) {
		const fn = magicOf(a, magic);
		if (fn) return callMagic(fn, [b]);
	}

	switch (op) {
		case "+":
			if (a instanceof NumberValue && b instanceof NumberValue) return num(a.value + b.value);
			if (a instanceof StringValue && b instanceof StringValue) return new StringValue(a.value + b.value);
			if (a instanceof ListValue && b instanceof ListValue) return new ListValue([...a.items, ...b.items]);
			if (a instanceof TupleValue && b instanceof TupleValue) return new TupleValue([...a.items, ...b.items]);
			break;
		case "-":
			return num(needNumber(a, op) - needNumber(b, op));
		case "*":
			if (a instanceof StringValue && b instanceof NumberValue) return new StringValue(a.value.repeat(Math.max(0, b.value)));
			if (a instanceof ListValue && b instanceof NumberValue) {
				const out: SigilValue[] = [];
				for (let i = 0; i < b.value; i++) out.push(...a.items);
				return new ListValue(out);
			}
			return num(needNumber(a, op) * needNumber(b, op));
		case "/": {
			const d = needNumber(b, op);
			if (d === 0) throw new SigilThrow("除以零", "runtime");
			return num(needNumber(a, op) / d);
		}
		case "//": {
			const d = needNumber(b, op);
			if (d === 0) throw new SigilThrow("除以零", "runtime");
			return num(Math.floor(needNumber(a, op) / d));
		}
		case "%": {
			const d = needNumber(b, op);
			if (d === 0) throw new SigilThrow("取模零", "runtime");
			return num(((needNumber(a, op) % d) + d) % d);
		}
		case "%%": {
			const d = needNumber(b, op);
			if (d === 0) throw new SigilThrow("取模零", "runtime");
			return num(needNumber(a, op) % d);
		}
		case "**":
			return num(needNumber(a, op) ** needNumber(b, op));
		case "&":
			return num(needNumber(a, op) & needNumber(b, op));
		case "|":
			return num(needNumber(a, op) | needNumber(b, op));
		case "^":
			return num(needNumber(a, op) ^ needNumber(b, op));
		case "<<":
			return num(needNumber(a, op) << needNumber(b, op));
		case ">>":
			return num(needNumber(a, op) >> needNumber(b, op));
		case ">>>":
			return num(needNumber(a, op) >>> needNumber(b, op));
		case "==":
			return bool(a.equals(b));
		case "===":
			return bool(a === b);
		case "!=":
			return bool(!a.equals(b));
		case "<":
		case "<=":
		case ">":
		case ">=": {
			const cmp = compare(a, b);
			return bool(op === "<" ? cmp < 0 : op === "<=" ? cmp <= 0 : op === ">" ? cmp > 0 : cmp >= 0);
		}
		case "in": {
			if (b instanceof DictValue) return bool(b.has(a));
			if (b instanceof ListValue) return bool(b.items.some((v) => v.equals(a)));
			if (b instanceof TupleValue) return bool(b.items.some((v) => v.equals(a)));
			if (b instanceof StringValue && a instanceof StringValue) return bool(b.value.includes(a.value));
			break;
		}
		case "&&":
			return bool(a.truthy() && b.truthy());
		case "||":
			return bool(a.truthy() || b.truthy());
	}
	throw new SigilThrow(
		`不支持 ${a.typeName} ${op} ${b.typeName}`,
		"type",
	);
}

function compare(a: SigilValue, b: SigilValue): number {
	if (a instanceof NumberValue && b instanceof NumberValue) return a.value - b.value;
	if (a instanceof StringValue && b instanceof StringValue) return a.value < b.value ? -1 : a.value > b.value ? 1 : 0;
	const magic = magicOf(a, "<") ?? magicOf(a, "$lt$");
	if (magic) {
		const lt = callMagic(magic, [b]).truthy();
		if (lt) return -1;
		const eq = magicOf(a, "$eq$");
		if (eq && callMagic(eq, [b]).truthy()) return 0;
		return 1;
	}
	throw new SigilThrow(`不可比较：${a.typeName} 与 ${b.typeName}`, "type");
}

export function unary(op: string, a: SigilValue): SigilValue {
	switch (op) {
		case "-": {
			const magic = magicOf(a, "$neg$");
			if (magic) return callMagic(magic, []);
			return num(-needNumber(a, op));
		}
		case "+":
			return a;
		case "~": {
			const magic = magicOf(a, "$bnot$");
			if (magic) return callMagic(magic, []);
			return num(~needNumber(a, op));
		}
		case "!": {
			const magic = magicOf(a, "$not$");
			if (magic) return callMagic(magic, []);
			return bool(!a.truthy());
		}
	}
	throw new SigilThrow(`未知一元运算符 ${op}`, "runtime");
}

export interface SliceSpec {
	start: SigilValue | null;
	stop: SigilValue | null;
	step: SigilValue | null;
}

function normIndex(i: number, len: number): number {
	return i < 0 ? len + i : i;
}

export function getIndex(obj: SigilValue, index: SigilValue): SigilValue {
	if (obj instanceof DictValue) {
		const v = obj.get(index);
		if (v === undefined) throw new SigilThrow(`字典里没有键 ${index.repr()}`, "runtime");
		return v;
	}
	if (obj instanceof ListValue || obj instanceof TupleValue) {
		const items = obj instanceof ListValue ? obj.items : obj.items;
		const i = normIndex(needNumber(index, "[]"), items.length);
		if (i < 0 || i >= items.length) throw new SigilThrow(`下标越界：${i}`, "runtime");
		return items[i]!;
	}
	if (obj instanceof StringValue) {
		const chars = [...obj.value];
		const i = normIndex(needNumber(index, "[]"), chars.length);
		if (i < 0 || i >= chars.length) throw new SigilThrow(`下标越界：${i}`, "runtime");
		return new StringValue(chars[i]!);
	}
	const fn = magicOf(obj, "$getitem$");
	if (fn) return callMagic(fn, [index]);
	throw new SigilThrow(`<${obj.typeName}> 不支持下标`, "type");
}

export function getSlice(obj: SigilValue, spec: SliceSpec): SigilValue {
	const start = spec.start ? needNumber(spec.start, "[:]") : null;
	const stop = spec.stop ? needNumber(spec.stop, "[:]") : null;
	const step = spec.step ? needNumber(spec.step, "[:]") : 1;
	if (step === 0) throw new SigilThrow("切片步长不能是 0", "runtime");

	const pick = (n: number) => {
		const from = start === null ? (step > 0 ? 0 : n - 1) : normIndex(start, n);
		const to = stop === null ? (step > 0 ? n : -1) : normIndex(stop, n);
		const out: number[] = [];
		if (step > 0) for (let i = Math.max(0, from); i < Math.min(n, to); i += step) out.push(i);
		else for (let i = Math.min(n - 1, from); i > Math.max(-1, to); i += step) out.push(i);
		return out;
	};

	if (obj instanceof ListValue) return new ListValue(pick(obj.items.length).map((i) => obj.items[i]!));
	if (obj instanceof TupleValue) return new TupleValue(pick(obj.items.length).map((i) => obj.items[i]!));
	if (obj instanceof StringValue) {
		const chars = [...obj.value];
		return new StringValue(pick(chars.length).map((i) => chars[i]!).join(""));
	}
	throw new SigilThrow(`<${obj.typeName}> 不支持切片`, "type");
}

export function setIndex(obj: SigilValue, index: SigilValue, value: SigilValue): void {
	if (obj instanceof DictValue) {
		obj.set(index, value);
		return;
	}
	if (obj instanceof ListValue) {
		const i = normIndex(needNumber(index, "[]"), obj.items.length);
		if (i < 0 || i >= obj.items.length) throw new SigilThrow(`下标越界：${i}`, "runtime");
		obj.items[i] = value;
		return;
	}
	const fn = magicOf(obj, "$setitem$");
	if (fn) {
		callMagic(fn, [index, value]);
		return;
	}
	throw new SigilThrow(`<${obj.typeName}> 不支持下标赋值`, "type");
}

export function length(obj: SigilValue): SigilValue {
	const magic = magicOf(obj, "$len$");
	if (magic) return callMagic(magic, []);
	if (obj instanceof ListValue) return num(obj.items.length);
	if (obj instanceof TupleValue) return num(obj.items.length);
	if (obj instanceof StringValue) return num([...obj.value].length);
	if (obj instanceof DictValue) return num(obj.entries.size);
	throw new SigilThrow(`<${obj.typeName}> 没有长度`, "type");
}

/** foreach 用：拿到可迭代元素 */
export function iterate(obj: SigilValue): SigilValue[] {
	const magic = magicOf(obj, "$iter$");
	if (magic) {
		const it = callMagic(magic, []);
		const inner = it.iterate();
		if (inner) return inner;
		throw new SigilThrow("$iter$ 必须返回可迭代对象", "type");
	}
	const direct = obj.iterate();
	if (direct) return direct;
	throw new SigilThrow(`<${obj.typeName}> 不可迭代`, "type");
}
