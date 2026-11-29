/** Sigil 对外 API：嵌入宿主只需要这几样东西。 */
export { Interpreter } from "./runtime/interpreter.js";
export { Host, type ExportImpl } from "./runtime/host.js";
export { createDemoHost } from "./runtime/builtins.js";
export * from "./runtime/values.js";
export { SigilThrow } from "./runtime/errors.js";
export { Scope } from "./runtime/scope.js";

import { createDemoHost } from "./runtime/builtins.js";
import { Host } from "./runtime/host.js";
import { Interpreter } from "./runtime/interpreter.js";
import type { SigilValue } from "./runtime/values.js";

export interface RunOptions {
	host?: Host;
	filename?: string;
}

/** 一次性执行一段源码，返回程序值 */
export function run(source: string, options: RunOptions = {}): SigilValue {
	const interp = new Interpreter(options.host ?? createDemoHost());
	return interp.run(source, options.filename);
}

export { Interpreter as VM };
