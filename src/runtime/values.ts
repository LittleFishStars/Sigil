/**
 * Sigil 对象模型 —— 参考 Python：一切都是对象，每个对象都有自己的类型对象。
 *
 *   SigilValue      所有值的基类（属性查找 / 调用 / 真值 / 字符串化）
 *   ClassValue      类对象（方法表、基类、类属性）；enum / struct 也是它
 *   InstanceValue   实例（字段字典 + 类方法绑定成 BoundMethod）
 *   FunctionValue   用户函数（闭包 = 声明处的 Scope）
 *   NativeFunction  宿主注入的函数
 *
 * 运算符一律先查魔法名（$add$ 等），查不到再走内建实现，见 ops.ts。
 */

export type NamedArgs = Map<string, SigilValue>;

export abstract class SigilValue {
	abstract get typeName(): string;

	/** 读属性：默认什么都读不到，子类按需覆盖 */
	getAttr(_name: string): SigilValue | undefined {
		return undefined;
	}

	/** 写属性：默认只读 */
	setAttr(name: string, _value: SigilValue): void {
		throw new Error(`<${this.typeName}> 没有可写属性 ${name}`);
	}

	get callable(): boolean {
		return false;
	}

	call(_pos: SigilValue[], _named: NamedArgs): SigilValue {
		throw new Error(`<${this.typeName}> 不可调用`);
	}

	/** 往里写的字符串形式（@print 用） */
	abstract str(): string;

	/** 给工具看的字符串形式（字符串带引号） */
	repr(): string {
		return this.str();
	}

	truthy(): boolean {
		return true;
	}

	equals(other: SigilValue): boolean {
		return this === other;
	}

	/** 可迭代则返回元素，否则 null */
	iterate(): SigilValue[] | null {
		return null;
	}
}

// ────────────────────────────── 基本值 ──────────────────────────────

export class NullValue extends SigilValue {
	static readonly instance = new NullValue();
	get typeName() {
		return "null";
	}
	str() {
		return "null";
	}
	truthy() {
		return false;
	}
	equals(o: SigilValue) {
		return o instanceof NullValue;
	}
}

export class BoolValue extends SigilValue {
	static readonly TRUE = new BoolValue(true);
	static readonly FALSE = new BoolValue(false);
	get typeName() {
		return "bool";
	}
	constructor(readonly value: boolean) {
		super();
	}
	str() {
		return this.value ? "true" : "false";
	}
	truthy() {
		return this.value;
	}
	equals(o: SigilValue) {
		return o instanceof BoolValue && o.value === this.value;
	}
}

export class NumberValue extends SigilValue {
	get typeName() {
		return "number";
	}
	constructor(readonly value: number) {
		super();
	}
	str() {
		if (Number.isInteger(this.value)) return String(this.value);
		return String(this.value);
	}
	truthy() {
		return this.value !== 0 && !Number.isNaN(this.value);
	}
	equals(o: SigilValue) {
		return o instanceof NumberValue && o.value === this.value;
	}
}

export class StringValue extends SigilValue {
	get typeName() {
		return "string";
	}
	constructor(readonly value: string) {
		super();
	}
	str() {
		return this.value;
	}
	repr() {
		return JSON.stringify(this.value);
	}
	truthy() {
		return this.value.length > 0;
	}
	equals(o: SigilValue) {
		return o instanceof StringValue && o.value === this.value;
	}
	iterate(): SigilValue[] | null {
		return [...this.value].map((c) => new StringValue(c));
	}
}

export class ListValue extends SigilValue {
	get typeName() {
		return "list";
	}
	constructor(public items: SigilValue[]) {
		super();
	}
	str() {
		return `[${this.items.map((v) => v.repr()).join(", ")}]`;
	}
	truthy() {
		return this.items.length > 0;
	}
	equals(o: SigilValue) {
		return (
			o instanceof ListValue &&
			o.items.length === this.items.length &&
			this.items.every((v, i) => v.equals(o.items[i]!))
		);
	}
	iterate() {
		return this.items;
	}
	getAttr(name: string): SigilValue | undefined {
		if (name === "$len$") return new NativeFunction("$len$", () => new NumberValue(this.items.length));
		return undefined;
	}
}

export class TupleValue extends SigilValue {
	get typeName() {
		return "tuple";
	}
	constructor(public items: SigilValue[]) {
		super();
	}
	str() {
		const body = this.items.map((v) => v.repr()).join(", ");
		return this.items.length === 1 ? `(${body},)` : `(${body})`;
	}
	truthy() {
		return this.items.length > 0;
	}
	equals(o: SigilValue) {
		return (
			o instanceof TupleValue &&
			o.items.length === this.items.length &&
			this.items.every((v, i) => v.equals(o.items[i]!))
		);
	}
	iterate() {
		return this.items;
	}
}

export class DictValue extends SigilValue {
	get typeName() {
		return "dict";
	}
	/** 用「键的规范字符串」当 Map 的键，保留原始键对象用于展示 */
	readonly entries = new Map<string, { key: SigilValue; value: SigilValue }>();

	constructor(entries: Array<[SigilValue, SigilValue]> = []) {
		super();
		for (const [k, v] of entries) this.set(k, v);
	}

	static keyOf(key: SigilValue): string {
		if (key instanceof StringValue) return `s:${key.value}`;
		if (key instanceof NumberValue) return `n:${key.value}`;
		if (key instanceof BoolValue) return `b:${key.value}`;
		if (key instanceof NullValue) return "null";
		return `o:${JSON.stringify(key.repr())}`;
	}

	set(key: SigilValue, value: SigilValue): void {
		this.entries.set(DictValue.keyOf(key), { key, value });
	}

	get(key: SigilValue): SigilValue | undefined {
		return this.entries.get(DictValue.keyOf(key))?.value;
	}

	has(key: SigilValue): boolean {
		return this.entries.has(DictValue.keyOf(key));
	}

	/** 支持 d.key 形式取键（键是字符串时） */
	getAttr(name: string): SigilValue | undefined {
		return this.get(new StringValue(name));
	}

	str() {
		const body = [...this.entries.values()]
			.map(({ key, value }) => `${key.repr()}: ${value.repr()}`)
			.join(", ");
		return `{${body}}`;
	}
	truthy() {
		return this.entries.size > 0;
	}
	iterate(): SigilValue[] | null {
		return [...this.entries.values()].map(({ key }) => key);
	}
}

// ────────────────────────────── 函数 ──────────────────────────────

export interface ParamSpec {
	/** 无默认值的形参，顺序固定 */
	required: string[];
	/** 有默认值的形参，默认值在**声明时**求值（Python 同款语义） */
	optional: Array<{ name: string; value: SigilValue }>;
	/** *rest：收多余位置实参 */
	rest?: string;
	/** **named：收多余命名实参 */
	namedRest?: string;
}

export class FunctionValue extends SigilValue {
	get typeName() {
		return "function";
	}
	get callable() {
		return true;
	}
	constructor(
		public name: string,
		public params: ParamSpec,
		private readonly impl: (pos: SigilValue[], named: NamedArgs) => SigilValue,
	) {
		super();
	}
	call(pos: SigilValue[], named: NamedArgs): SigilValue {
		return this.impl(pos, named);
	}
	str() {
		return `<fun ${this.name || "匿名"}>`;
	}
	/** 让同一个函数绑定到实例上，成为方法 */
	bind(self: InstanceValue): BoundMethod {
		return new BoundMethod(this, self);
	}
}

export class BoundMethod extends SigilValue {
	get typeName() {
		return "method";
	}
	get callable() {
		return true;
	}
	constructor(
		public readonly fn: FunctionValue,
		public readonly self: InstanceValue,
	) {
		super();
	}
	call(pos: SigilValue[], named: NamedArgs): SigilValue {
		return this.fn.call([this.self, ...pos], named);
	}
	str() {
		return `<method ${this.fn.name}>`;
	}
}

export class NativeFunction extends SigilValue {
	get typeName() {
		return "native";
	}
	get callable() {
		return true;
	}
	constructor(
		public name: string,
		private readonly impl: (pos: SigilValue[], named: NamedArgs) => SigilValue,
	) {
		super();
	}
	call(pos: SigilValue[], named: NamedArgs): SigilValue {
		return this.impl(pos, named);
	}
	str() {
		return `<native ${this.name}>`;
	}
}

// ────────────────────────────── 类与实例 ──────────────────────────────

export class ClassValue extends SigilValue {
	get typeName() {
		return "class";
	}
	get callable() {
		return true;
	}
	readonly methods = new Map<string, SigilValue>();
	readonly classFields = new Map<string, SigilValue>();
	readonly bases: ClassValue[] = [];

	constructor(public name: string) {
		super();
	}

	lookupMethod(name: string): SigilValue | undefined {
		const own = this.methods.get(name);
		if (own) return own;
		for (const b of this.bases) {
			const inherited = b.lookupMethod(name);
			if (inherited) return inherited;
		}
		return undefined;
	}

	getAttr(name: string): SigilValue | undefined {
		return this.classFields.get(name) ?? this.lookupMethod(name);
	}

	/** 是不是某个类的子类（含自身） */
	isSubclassOf(other: ClassValue): boolean {
		if (this === other) return true;
		return this.bases.some((b) => b.isSubclassOf(other));
	}

	call(pos: SigilValue[], named: NamedArgs): SigilValue {
		const instance = new InstanceValue(this);
		const init = this.lookupMethod("$init$");
		if (init) init.call([instance, ...pos], named);
		else if (pos.length > 0 || named.size > 0)
			throw new Error(`<class ${this.name}> 没有 $init$，不接受构造参数`);
		return instance;
	}

	str() {
		return `<class ${this.name}>`;
	}
}

export class InstanceValue extends SigilValue {
	get typeName() {
		return this.cls.name;
	}
	readonly fields = new Map<string, SigilValue>();

	constructor(public readonly cls: ClassValue) {
		super();
	}

	getAttr(name: string): SigilValue | undefined {
		const field = this.fields.get(name);
		if (field) return field;
		const method = this.cls.lookupMethod(name);
		if (method instanceof FunctionValue) return method.bind(this);
		return method;
	}

	setAttr(name: string, value: SigilValue): void {
		this.fields.set(name, value);
	}

	call(pos: SigilValue[], named: NamedArgs): SigilValue {
		const call = this.cls.lookupMethod("$call$");
		if (!call) throw new Error(`<${this.cls.name}> 实例不可调用`);
		return call.call([this, ...pos], named);
	}

	truthy(): boolean {
		const bool = this.cls.lookupMethod("$bool$");
		if (bool) return bool.call([this], new Map()).truthy();
		return true;
	}

	str(): string {
		const str = this.cls.lookupMethod("$str$");
		if (str) return str.call([this], new Map()).str();
		return `<${this.cls.name} 实例>`;
	}

	repr(): string {
		return this.str();
	}

	equals(other: SigilValue): boolean {
		const eq = this.cls.lookupMethod("$eq$");
		if (eq && other instanceof InstanceValue && other.cls.isSubclassOf(this.cls))
			return eq.call([this, other], new Map()).truthy();
		return this === other;
	}
}

// ────────────────────────────── 小工具 ──────────────────────────────

export const NULL = NullValue.instance;
export const TRUE = BoolValue.TRUE;
export const FALSE = BoolValue.FALSE;

export function bool(v: boolean): SigilValue {
	return v ? TRUE : FALSE;
}

export function num(v: number): SigilValue {
	return new NumberValue(v);
}

export function str(v: string): SigilValue {
	return new StringValue(v);
}
