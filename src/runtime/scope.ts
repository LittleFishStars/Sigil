import { SigilThrow } from "./errors.js";
import type { SigilValue } from "./values.js";

export interface Binding {
	value: SigilValue;
	const: boolean;
}

/** 词法作用域链。块级作用域靠 child() 新建一层；函数闭包就是它捕获的那一层。 */
export class Scope {
	readonly vars = new Map<string, Binding>();

	constructor(readonly parent: Scope | null = null, readonly name = "block") {}

	child(name = "block"): Scope {
		return new Scope(this, name);
	}

	declare(name: string, value: SigilValue, isConst = false): void {
		this.vars.set(name, { value, const: isConst });
	}

	/** 沿链查找；找不到返回 undefined */
	lookup(name: string): Binding | undefined {
		let s: Scope | null = this;
		while (s) {
			const b = s.vars.get(name);
			if (b) return b;
			s = s.parent;
		}
		return undefined;
	}

	/** 赋值：找到最近一层就改，返回 false 表示没声明过 */
	assign(name: string, value: SigilValue): boolean {
		let s: Scope | null = this;
		while (s) {
			const b = s.vars.get(name);
			if (b) {
				if (b.const) throw new SigilThrow(`常量 ${name} 不可重新赋值`, "runtime");
				b.value = value;
				return true;
			}
			s = s.parent;
		}
		return false;
	}
}
