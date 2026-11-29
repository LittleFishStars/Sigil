/** Sigil 运行时错误：既可以是语言内的值（被 throw / catch），也可以是宿主侧异常。 */

export type ErrorKind = "syntax" | "type" | "runtime" | "host" | "timeout";

/** 语言内抛出的错误值 —— 会被 `catch (e)` 捕获，e 就是这个对象 */
export class SigilThrow extends Error {
	constructor(
		public readonly payload: unknown,
		public readonly kind: ErrorKind = "runtime",
		message = "",
	) {
		super(message || String(payload));
		this.name = "SigilThrow";
	}
}

/** 控制流用异常：break / continue / return 都不走函数返回值 */
export class BreakSignal extends Error {
	constructor(public readonly label: string | number | null = null) {
		super("break");
	}
}

export class ContinueSignal extends Error {
	constructor(public readonly label: string | number | null = null) {
		super("continue");
	}
}

export class ReturnSignal extends Error {
	constructor(public readonly value: unknown) {
		super("return");
	}
}

export function typeError(message: string): never {
	throw new SigilThrow(message, "type", message);
}

export function runtimeError(message: string): never {
	throw new SigilThrow(message, "runtime", message);
}
