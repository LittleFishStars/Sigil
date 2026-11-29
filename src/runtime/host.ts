/** 宿主接口：`@名字` 导出与 `when @名字` 触发器都注册在这里，语法层不认识任何具体名字。 */
import { SigilThrow } from "./errors.js";
import { NULL, NativeFunction, SigilValue, StringValue, type NamedArgs } from "./values.js";

export type ExportImpl = (pos: SigilValue[], named: NamedArgs) => SigilValue;

export class Host {
	readonly exports = new Map<string, ExportImpl>();
	readonly triggers = new Map<string, Array<(pos: SigilValue[], named: NamedArgs) => void>>();

	register(name: string, impl: ExportImpl): void {
		this.exports.set(name, impl);
	}

	call(name: string, pos: SigilValue[], named: NamedArgs): SigilValue {
		const impl = this.exports.get(name);
		if (!impl) throw new SigilThrow(`宿主没有提供 @${name}`, "host", `未知导出 @${name}`);
		try {
			return impl(pos, named);
		} catch (e) {
			if (e instanceof SigilThrow) throw e;
			throw new SigilThrow((e as Error).message, "host", `@${name} 调用失败：${(e as Error).message}`);
		}
	}

	on(name: string, handler: (pos: SigilValue[], named: NamedArgs) => void): void {
		const list = this.triggers.get(name) ?? [];
		list.push(handler);
		this.triggers.set(name, list);
	}

	/** 宿主侧调用：触发某个 when 注册的处理器；返回触发了几次 */
	fire(name: string, pos: SigilValue[] = [], named: NamedArgs = new Map()): number {
		const list = this.triggers.get(name) ?? [];
		for (const h of list) h(pos, named);
		return list.length;
	}
}
