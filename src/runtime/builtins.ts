/** 内置导出：@print / @log / 类型转换等最小集，宿主可以覆盖或补充。 */
import { Host } from "./host.js";
import { NULL, NativeFunction, NumberValue, SigilValue, StringValue } from "./values.js";

export interface DemoHostOptions {
	out?: (line: string) => void;
}

export function createDemoHost(opts: DemoHostOptions = {}): Host {
	const host = new Host();
	const out = opts.out ?? ((line: string) => console.log(line));

	host.register("print", (pos) => {
		out(pos.map((v) => v.str()).join(" "));
		return NULL;
	});
	host.register("log", (pos) => {
		out(`[log] ${pos.map((v) => v.str()).join(" ")}`);
		return NULL;
	});
	host.register("reply", (pos) => {
		out(`[reply] ${pos.map((v) => v.str()).join(" ")}`);
		return NULL;
	});
	host.register("str", (pos) => new StringValue(pos[0]?.str() ?? ""));
	host.register("num", (pos) => {
		const v = pos[0];
		if (v instanceof NumberValue) return v;
		const n = Number(v?.str());
		return new NumberValue(Number.isNaN(n) ? 0 : n);
	});
	host.register("len", (pos) => {
		const v = pos[0] as SigilValue;
		const items = v?.iterate();
		return new NumberValue(items ? items.length : (v?.str().length ?? 0));
	});
	return host;
}
