/**
 * Sigil 解释器（Visitor 模式，直接在 ANTLR 语法树上求值）。
 *
 * 作用域显式传递：每个求值方法都收 (ctx, scope)，闭包就是函数声明时捕获的那一层。
 * 语义要点（参考 Python）：
 * - 一切都是对象，值都是 SigilValue 的子类实例
 * - 块自带作用域，块的值 = 末尾裸表达式的值
 * - break / continue / return 用内部异常实现
 * - 运算符先查魔法名（ops.ts），查不到走内建
 * - 方法里可以直接写字段名（隐式 self）
 */
import { CharStreams, CommonTokenStream, ParserRuleContext } from "antlr4";
import SigilCore from "../parser/SigilCore.js";
import SigilCoreVisitor from "../parser/SigilCoreVisitor.js";
import SigilLexer from "../parser/SigilLexer.js";
import { BreakSignal, ContinueSignal, ReturnSignal, SigilThrow } from "./errors.js";
import { Host } from "./host.js";
import { binary, getIndex, getSlice, iterate, setIndex, unary } from "./ops.js";
import { Scope } from "./scope.js";
import {
	BoundMethod,
	ClassValue,
	DictValue,
	FunctionValue,
	InstanceValue,
	ListValue,
	NULL,
	NumberValue,
	SigilValue,
	StringValue,
	TupleValue,
	bool,
	num,
	type NamedArgs,
	type ParamSpec,
} from "./values.js";

const MAX_STEPS = 5_000_000;

const ctxName = (c: unknown): string => (c as { constructor?: { name?: string } })?.constructor?.name ?? "";

/** 规则名 → ruleIndex（生成代码里的静态表） */
const RULE_INDEX = new Map<string, number>(
	(SigilCore as unknown as { ruleNames: string[] }).ruleNames.map((n, i) => [n, i]),
);

/** 取出某条规则的全部子节点。注意 labeled 备选（如 InfixAddSubOperationContext）是 ExprContext 的子类，
 *  所以按 ruleIndex 匹配，不能按类名精确比较。 */
/** 调用方习惯写 "ExprContext"，映射表里是 "expr"，这里统一去掉 Context 后缀 */
function ruleIndexOf(rule: string): number | undefined {
	let name = rule.endsWith("Context") ? rule.slice(0, -"Context".length) : rule;
	name = name.charAt(0).toLowerCase() + name.slice(1); // ExprContext → expr
	return RULE_INDEX.get(name);
}

function kids(ctx: any, rule: string): any[] {
	const idx = ruleIndexOf(rule);
	if (idx === undefined) return [];
	return (ctx?.children ?? []).filter((c: any) => c?.ruleIndex === idx);
}
function kid(ctx: any, rule: string): any {
	return kids(ctx, rule)[0];
}
function texts(ctx: any, rule: string): string[] {
	return kids(ctx, rule).map((c) => c.getText());
}

export class Interpreter extends SigilCoreVisitor<SigilValue> {
	private steps = 0;
	private fileScope = new Scope(null, "global");
	/** include 进来的头文件（名字 → 声明文本），纯元信息 */
	readonly headers = new Map<string, string[]>();
	/** 正在解析的类体：遇到 funcExpression 时造方法而不是普通函数 */
	private methodMode = false;

	/** 内建类型：所有类的根 */
	static readonly Object = (() => {
		const klass = new ClassValue("Object");
		klass.classFields.set("$str$", new FunctionValue("$str$", { required: ["self"], optional: [] }, ([self]) =>
			new StringValue(`<${self?.typeName ?? "Object"}>`),
		));
		return klass;
	})();

	constructor(readonly host: Host = new Host()) {
		super();
		this.fileScope.declare("Object", Interpreter.Object, true);
	}

	// ───────────────────────── 入口 ─────────────────────────

	run(source: string, filename = "<source>"): SigilValue {
		const lexer = new SigilLexer(CharStreams.fromString(source));
		const errors: string[] = [];
		// ANTLR 会调这四个方法，缺一个都会在下一次歧义上报时炸掉
		const listener = {
			syntaxError: (_r: unknown, _o: unknown, line: number, col: number, msg: string) =>
				errors.push(`${line}:${col} ${msg}`),
			reportAmbiguity: () => {},
			reportAttemptingFullContext: () => {},
			reportContextSensitivity: () => {},
		};
		lexer.removeErrorListeners();
		lexer.addErrorListener(listener as never);

		const parser = new SigilCore(new CommonTokenStream(lexer));
		parser.removeErrorListeners();
		parser.addErrorListener(listener as never);

		const program = parser.program();
		if (errors.length > 0) {
			throw new SigilThrow(`${filename}: ${errors[0]}`, "syntax", `${filename}: ${errors[0]}`);
		}
		return this.visitProgram(program);
	}

	runFile(path: string): SigilValue {
		const fs = require("node:fs") as typeof import("node:fs");
		return this.run(fs.readFileSync(path, "utf8"), path);
	}

	private tick(): void {
		if (++this.steps > MAX_STEPS) throw new SigilThrow("步数超限（可能是死循环）", "timeout");
	}

	// ───────────────────────── 程序 / 语句 ─────────────────────────

	visitProgram = (ctx: any): SigilValue => {
		for (const inc of kids(ctx, "IncludeStatementContext")) {
			this.headers.set(inc.STRING().getText().slice(1, -1), []);
		}
		for (const st of kids(ctx, "StatementContext")) this.evExpr(kid(st, "ExprContext"), this.fileScope);
		const tail = kid(ctx, "ExprContext");
		return tail ? this.evExpr(tail, this.fileScope) : NULL;
	}

	// ───────────────────────── 表达式求值 ─────────────────────────

	private evExpr(ctx: any, scope: Scope): SigilValue {
		if (!ctx) return NULL;
		this.tick();
		return this.dispatch(ctx, scope);
	}

	/** 表达式主体分派：先看 labeled 备选，再看具体规则 */
	private dispatch(ctx: any, scope: Scope): SigilValue {
		const n = ctxName(ctx);
		switch (n) {
			// 运算
			case "InvokeContext": {
				const target = this.evExpr(kid(ctx, "ExprContext"), scope);
				const name = kid(ctx, "NameContext").getText();
				const argsCtx = kid(ctx, "CallArgsContext");
				if (!argsCtx) return this.getMember(target, name);
				const { pos, named } = this.evalArgs(argsCtx, scope);
				return this.callValue(this.getMember(target, name), pos, named);
			}
			case "SelectContext": {
				const exprs = kids(ctx, "ExprContext");
				const target = this.evExpr(exprs[0], scope);
				const slice = kids(ctx, "SliceContext")[0];
				if (slice) {
					const parts = kids(slice, "ExprContext");
					return getSlice(target, {
						start: parts[0] ? this.evExpr(parts[0], scope) : null,
						stop: parts[1] ? this.evExpr(parts[1], scope) : null,
						step: parts[2] ? this.evExpr(parts[2], scope) : null,
					});
				}
				return getIndex(target, this.evExpr(exprs[1], scope));
			}
			case "PrefixOperationContext": {
				const op = (ctx.children ?? [])[0]?.getText?.() ?? "-";
				const operand = this.evExpr(kid(ctx, "ExprContext"), scope);
				return unary(op === "~" ? "~" : op === "!" ? "!" : op, operand);
			}
			case "PostfixOperationContext": {
				const targetCtx = kid(ctx, "ExprContext");
				const op = ctx.getChild(1).getText();
				const old = this.evExpr(targetCtx, scope);
				const next = num((old as NumberValue).value + (op === "++" ? 1 : -1));
				this.assign(targetCtx, next, scope);
				return old;
			}
			case "InfixPowOperationContext":
			case "InfixMulDivOperationContext":
			case "InfixAddSubOperationContext":
			case "BitShiftOperationContext":
			case "BitLogicOperationContext":
			case "LogicCompareOperationContext":
			case "LogicEqualOperationContext":
			case "InOperationContext": {
				const [l, r] = kids(ctx, "ExprContext");
				const op = ctxName(ctx) === "InOperationContext" ? "in" : ctx.getChild(1).getText();
				return binary(op, this.evExpr(l, scope), this.evExpr(r, scope));
			}
			case "LogicAndOperationContext": {
				const [l, r] = kids(ctx, "ExprContext");
				const left = this.evExpr(l, scope);
				return left.truthy() ? this.evExpr(r, scope) : left;
			}
			case "LogicOrOperationContext": {
				const [l, r] = kids(ctx, "ExprContext");
				const left = this.evExpr(l, scope);
				return left.truthy() ? left : this.evExpr(r, scope);
			}
			case "AssignOperationContext": {
				const targetCtx = kid(ctx, "LvalueContext");
				const op = ctx.getChild(1).getText();
				const rhs = this.evExpr(kid(ctx, "ExprContext"), scope);
				if (op === "=") {
					this.assignLvalue(targetCtx, rhs, scope);
					return rhs;
				}
				const current = this.readLvalue(targetCtx, scope);
				const value = binary(op.slice(0, -1), current, rhs);
				this.assignLvalue(targetCtx, value, scope);
				return value;
			}
			case "AtomContext":
				return this.dispatch(kid(ctx, "AtomExprContext"), scope);

			// 原子
			case "AtomExprContext":
			case "DeclAtomContext":
			case "ControlAtomContext":
			case "DataAtomContext":
				return this.dispatch((ctx.children ?? [])[0], scope);

			// 字面量
			case "NumberExprContext":
				return num(Number(ctx.getText()));
			case "StringExprContext":
				return this.stringValue((ctx.children ?? [])[0]?.getText?.() ?? '""');
			case "BoolExprContext":
				return bool(ctx.getText() === "true");
			case "NullExprContext":
				return NULL;
			case "IdentifierExprContext":
				return this.lookup(kid(ctx, "NameContext").getText(), scope);

			// 容器
			case "ListExprContext": {
				const list = kid(ctx, "ListContext");
				return new ListValue(kids(list, "ExprContext").map((e) => this.evExpr(e, scope)));
			}
			case "TupleExprContext": {
				const tuple = kid(ctx, "TupleContext");
				return new TupleValue(kids(tuple, "ExprContext").map((e) => this.evExpr(e, scope)));
			}
			case "DictExprContext": {
				const dict = new DictValue();
				for (const p of kids(kid(ctx, "DictContext"), "PairContext")) {
					const [k, v] = this.evPair(p, scope);
					dict.set(k, v);
				}
				return dict;
			}
			case "PairExprContext": {
				const dict = new DictValue();
				const [k, v] = this.evPair(kid(ctx, "PairContext"), scope);
				dict.set(k, v);
				return dict;
			}
			case "ParenExprContext":
				return this.evExpr(kid(kid(ctx, "ParenContext"), "ExprContext"), scope);
			case "BlockExprContext":
				return this.evBlock(kid(ctx, "BlockContext"), scope, false);

			// 声明
			case "LetExprContext":
				return this.declareVars(kid(ctx, "LetExpressionContext"), scope, false);
			case "ConstExprContext":
				return this.declareVars(kid(ctx, "ConstExpressionContext"), scope, true);
			case "FuncExprContext":
				return this.makeUserFunction(kid(ctx, "FuncExpressionContext"), scope);

			// 类 / 枚举 / 结构体
			case "ClassExprContext":
				return this.makeClass(kid(ctx, "ClassExpressionContext"), scope);
			case "EnumExprContext":
				return this.makeEnum(kid(ctx, "EnumExpressionContext"), scope);
			case "StructExprContext":
				return this.makeStruct(kid(ctx, "StructExpressionContext"));
			case "StructInitExprContext":
				return this.makeStructInstance(kid(ctx, "StructInitContext"), scope);

			// 控制流
			case "IfElseExprContext":
				return this.evalIf(kid(ctx, "IfelseExpressionContext"), scope);
			case "WhileExprContext":
				return this.evalWhile(kid(ctx, "WhileExpressionContext"), scope);
			case "DoWhileExprContext":
				return this.evalDoWhile(kid(ctx, "DowhileExpressionContext"), scope);
			case "ForExprContext":
				return this.evalFor(kid(ctx, "ForExpressionContext"), scope);
			case "ForeachExprContext":
				return this.evalForeach(kid(ctx, "ForeachExpressionContext"), scope);
			case "BreakExprContext":
				throw new BreakSignal(this.jumpLabel(kid(ctx, "BreakExpressionContext")));
			case "ContinueExprContext":
				throw new ContinueSignal(this.jumpLabel(kid(ctx, "ContinueExpressionContext")));
			case "ReturnExprContext":
				throw new ReturnSignal(this.evExpr(kid(kid(ctx, "ReturnExpressionContext"), "ExprContext"), scope));
			case "ThrowExprContext": {
				const value = this.evExpr(kid(kid(ctx, "ThrowExpressionContext"), "ExprContext"), scope);
				throw new SigilThrow(value, "runtime", value.str());
			}
			case "TryExprContext":
				return this.evalTry(kid(ctx, "TryExpressionContext"), scope);
			case "SwitchExprContext":
				return this.evalSwitch(kid(ctx, "SwitchExpressionContext"), scope);

			// 普通函数调用 f(...)
			case "CallExprContext": {
				const call = kid(ctx, "CallExpressionContext");
				const name = (call.children ?? [])[0]?.getText?.() ?? "";
				const callee = this.lookup(name, scope);
				const argsCtx = kid(call, "CallArgsContext");
				if (!argsCtx) return this.callValue(callee, [], new Map());
				const { pos, named } = this.evalArgs(argsCtx, scope);
				return this.callValue(callee, pos, named);
			}

			// 宿主接口
			case "ExportExprContext":
				return this.evalExport(kid(ctx, "ExportExpressionContext"), scope);
			case "ImportExprContext":
				return this.runFile(kid(ctx, "ImportExpressionContext").STRING().getText().slice(1, -1));
			case "TriggerExprContext":
				return this.evalTrigger(kid(ctx, "TriggerExpressionContext"), scope);
		}
		throw new SigilThrow(`解释器不认识 ${n}`, "runtime");
	}

	// ───────────────────────── 细节实现 ─────────────────────────

	private stringValue(raw: string): StringValue {
		const m = /^([rf]{0,2})(['"`])([\s\S]*)\2$/u.exec(raw);
		if (!m) return new StringValue(raw);
		const [, prefix, , body] = m;
		return new StringValue(prefix.includes("r") ? body : unescape(body));
	}

	private evPair(pair: any, scope: Scope): [SigilValue, SigilValue] {
		const [k, v] = kids(pair, "ExprContext");
		return [this.evKey(k, scope), this.evExpr(v, scope)];
	}

	/** 字典键：先当表达式求值；未定义的裸名字则退回「名字即字符串键」（${a: 1} 里的 a） */
	private evKey(ctx: any, scope: Scope): SigilValue {
		try {
			return this.evExpr(ctx, scope);
		} catch (e) {
			const text = ctx?.getText?.() ?? "";
			if (e instanceof SigilThrow && /^[A-Za-z_][A-Za-z0-9_]*$/.test(text)) return new StringValue(text);
			throw e;
		}
	}

	private evBlock(block: any, outer: Scope, asMethodBody: boolean): SigilValue {
		const scope = outer.child("block");
		for (const st of kids(block, "StatementContext")) this.evExpr(kid(st, "ExprContext"), scope);
		const tail = kid(block, "ExprContext");
		return tail ? this.evExpr(tail, scope) : NULL;
	}

	// 变量
	private declareVars(decl: any, scope: Scope, isConst: boolean): SigilValue {
		const names = kids(kid(decl, "VarListContext"), "VarContext").map((v) => kid(v, "NameContext").getText());
		const inits = kids(decl, "ExprContext");
		if (names.length === 1) {
			const value = inits[0] ? this.evExpr(inits[0], scope) : NULL;
			scope.declare(names[0]!, value, isConst);
			return value;
		}
		// 解构：let a, b = $[1, 2];
		if (inits.length === 1) {
			const value = this.evExpr(inits[0]!, scope);
			const items = value.iterate();
			if (items) {
				if (items.length !== names.length)
					throw new SigilThrow(
						`解构数量不匹配：左边 ${names.length} 个名字，右边 ${items.length} 个元素`,
						"runtime",
					);
				names.forEach((n, i) => scope.declare(n, items[i]!, isConst));
				return value;
			}
		}
		if (inits.length !== names.length)
			throw new SigilThrow(`声明了 ${names.length} 个名字，给了 ${inits.length} 个初值`, "runtime");
		let last: SigilValue = NULL;
		names.forEach((n, i) => {
			last = this.evExpr(inits[i]!, scope);
			scope.declare(n, last, isConst);
		});
		return last;
	}

	// 赋值
	/** 给任意可写表达式赋值（标识符、成员、下标） */
	private assign(targetCtx: any, value: SigilValue, scope: Scope): void {
		const name = ctxName(targetCtx);
		switch (name) {
			case "AtomContext":
			case "AtomExprContext":
			case "DataAtomContext":
				return this.assign((targetCtx.children ?? [])[0], value, scope);
			case "IdentifierExprContext": {
				const id = kid(targetCtx, "NameContext").getText();
				if (scope.assign(id, value)) return;
				// 方法体里裸写字段名：写到隐式 self 上
				const self = scope.lookup("self");
				if (self && self.value instanceof InstanceValue) {
					self.value.fields.set(id, value);
					return;
				}
				throw new SigilThrow(`未声明的变量 ${id}`, "runtime");
			}
			case "InvokeContext": {
				const obj = this.evExpr(kid(targetCtx, "ExprContext"), scope);
				obj.setAttr(kid(targetCtx, "NameContext").getText(), value);
				return;
			}
			case "SelectContext": {
				const obj = this.evExpr(kid(targetCtx, "ExprContext"), scope);
				setIndex(obj, this.evExpr(kids(targetCtx, "ExprContext")[1], scope), value);
				return;
			}
		}
		throw new SigilThrow("该表达式不可赋值", "runtime");
	}

	private assignLvalue(lv: any, value: SigilValue, scope: Scope): void {
		const names = kids(lv, "NameContext");
		const indexes = kids(lv, "ExprContext");
		if (names.length === 1 && indexes.length === 0) {
			const name = names[0].getText();
			if (scope.assign(name, value)) return;
			// 方法体里裸写字段名 → 写到隐式 self 上
			const selfBinding = scope.lookup("self");
			if (selfBinding && selfBinding.value instanceof InstanceValue) {
				selfBinding.value.fields.set(name, value);
				return;
			}
			throw new SigilThrow(`未声明的变量 ${name}`, "runtime");
		}
		// a.b = v 或 a[k] = v：先解析到倒数第二层
		let obj = this.lookup(names[0].getText(), scope);
		for (let i = 1; i < names.length - 1; i++) obj = this.getMember(obj, names[i].getText());
		if (indexes.length > 0 && names.length === 1) {
			setIndex(obj, this.evExpr(indexes[0], scope), value);
			return;
		}
		if (indexes.length > 0) {
			// a.b[k] = v
			const lastIndex = indexes[indexes.length - 1];
			setIndex(obj, this.evExpr(lastIndex, scope), value);
			return;
		}
		obj.setAttr(names[names.length - 1].getText(), value);
	}

	private readLvalue(lv: any, scope: Scope): SigilValue {
		const names = kids(lv, "NameContext");
		const indexes = kids(lv, "ExprContext");
		let value = this.lookup(names[0].getText(), scope);
		for (let i = 1; i < names.length; i++) value = this.getMember(value, names[i].getText());
		for (const idx of indexes) value = getIndex(value, this.evExpr(idx, scope));
		return value;
	}

	private getMember(obj: SigilValue, name: string): SigilValue {
		const attr = obj.getAttr(name);
		if (attr === undefined) throw new SigilThrow(`<${obj.typeName}> 没有成员 ${name}`, "runtime");
		return attr;
	}

	private callValue(callee: SigilValue, pos: SigilValue[], named: NamedArgs): SigilValue {
		if (!callee.callable) throw new SigilThrow(`${callee.repr()} 不可调用`, "type");
		return callee.call(pos, named);
	}

	private evalArgs(ctx: any, scope: Scope): { pos: SigilValue[]; named: NamedArgs } {
		const pos: SigilValue[] = [];
		const named: NamedArgs = new Map();
		const positional = kid(ctx, "PosArgsContext");
		if (positional) for (const e of kids(positional, "ExprContext")) pos.push(this.evExpr(e, scope));
		const namedCtx = kid(ctx, "NamedArgsContext");
		if (namedCtx)
			for (const na of kids(namedCtx, "NamedArgContext")) {
				const name = (na.children ?? [])[0]?.getText?.() ?? "";
				named.set(name, this.evExpr(kid(na, "ExprContext"), scope));
			}
		return { pos, named };
	}

	// 函数
	private makeUserFunction(fnCtx: any, scope: Scope): FunctionValue {
		const params = this.evalParams(kid(fnCtx, "ArgListContext"), scope);
		const label = kid(fnCtx, "LabelPrefixContext");
		const name = label ? label.getText().replace(/[<>]/g, "") : "";
		const body = kid(fnCtx, "BlockContext");
		const isMethod = this.methodMode;
		const closure = scope;
		const self = this;
		const fn = new FunctionValue(name, params, (pos, named) => {
			const local = closure.child("function");
			let rest = pos;
			if (isMethod) {
				local.declare("self", pos[0] ?? NULL);
				rest = pos.slice(1);
			}
			self.bindParams(local, params, rest, named);
			try {
				return self.evBlock(body, local, false);
			} catch (e) {
				if (e instanceof ReturnSignal) return e.value as SigilValue;
				throw e;
			}
		});
		return fn;
	}

	private evalParams(argList: any, scope: Scope): ParamSpec {
		const spec: ParamSpec = { required: [], optional: [] };
		if (!argList) return spec;
		const reqs = kid(argList, "ArgReqsContext");
		if (reqs)
			for (const rp of kids(reqs, "RequiredParamContext"))
				spec.required.push(kid(kid(rp, "VarContext"), "NameContext").getText());
		const opts = kid(argList, "ArgOptsContext");
		if (opts)
			for (const op of kids(opts, "OptionalParamContext")) {
				const v = kid(op, "VarContext");
				spec.optional.push({
					name: kid(v, "NameContext").getText(),
					value: this.evExpr(kid(op, "ExprContext"), scope),
				});
			}
		const rest = kid(argList, "ArgRestContext");
		if (rest) {
			const star = kid(rest, "StarParamContext");
			if (star) spec.rest = kid(kid(star, "VarContext"), "NameContext").getText();
			const namedRest = kid(rest, "NamedRestParamContext");
			if (namedRest) spec.namedRest = kid(kid(namedRest, "VarContext"), "NameContext").getText();
		}
		return spec;
	}

	private bindParams(local: Scope, params: ParamSpec, pos: SigilValue[], named: NamedArgs): void {
		const used = new Set<string>();
		params.required.forEach((name, i) => {
			if (named.has(name)) {
				local.declare(name, named.get(name)!);
				used.add(name);
				return;
			}
			if (i >= pos.length) throw new SigilThrow(`缺少实参 ${name}`, "runtime", `缺少实参 ${name}`);
			local.declare(name, pos[i]!);
		});
		const offset = params.required.length;
		params.optional.forEach((p, i) => {
			if (named.has(p.name)) {
				local.declare(p.name, named.get(p.name)!);
				used.add(p.name);
				return;
			}
			const at = offset + i;
			local.declare(p.name, at < pos.length ? pos[at]! : p.value);
		});
		if (params.rest) local.declare(params.rest, new ListValue(pos.slice(offset + params.optional.length)));
		if (params.namedRest) {
			const extras = new DictValue();
			for (const [k, v] of named) if (!used.has(k)) extras.set(new StringValue(k), v);
			local.declare(params.namedRest, extras);
		}
	}

	// 类
	private makeClass(classCtx: any, scope: Scope): ClassValue {
		const klass = new ClassValue("class");
		klass.bases.push(Interpreter.Object);
		const argList = kid(classCtx, "ArgListContext");
		const reqs = argList ? kid(argList, "ArgReqsContext") : null;
		if (reqs)
			for (const rp of kids(reqs, "RequiredParamContext")) {
				const base = this.lookup(kid(kid(rp, "VarContext"), "NameContext").getText(), scope);
				if (base instanceof ClassValue) klass.bases.push(base);
			}
		const body = kid(classCtx, "BlockContext");
		if (body) {
			const classScope = scope.child("class-body");
			const savedMode = this.methodMode;
			this.methodMode = true;
			try {
				for (const st of kids(body, "StatementContext")) this.evExpr(kid(st, "ExprContext"), classScope);
				const tail = kid(body, "ExprContext");
				if (tail) this.evExpr(tail, classScope);
			} finally {
				this.methodMode = savedMode;
			}
			for (const [name, binding] of classScope.vars) {
				if (binding.value instanceof FunctionValue) klass.methods.set(name, binding.value);
				else klass.classFields.set(name, binding.value);
			}
		}
		return klass;
	}

	private makeEnum(enumCtx: any, scope: Scope): ClassValue {
		const klass = new ClassValue("enum");
		let next = 0;
		for (const item of kids(enumCtx, "EnumItemContext")) {
			const name = (item.children ?? [])[0]?.getText?.() ?? "";
			const valueExpr = kid(item, "ExprContext");
			const value = valueExpr ? this.evExpr(valueExpr, scope) : num(next);
			klass.classFields.set(name, value);
			next = value instanceof NumberValue ? value.value + 1 : next + 1;
		}
		return klass;
	}

	private makeStruct(structCtx: any): ClassValue {
		const klass = new ClassValue("struct");
		const fields: string[] = [];
		for (const v of kids(structCtx, "VarContext")) {
			const field = kid(v, "NameContext").getText();
			fields.push(field);
			klass.classFields.set(field, NULL);
		}
		(klass as unknown as { structFields: string[] }).structFields = fields;
		return klass;
	}

	private makeStructInstance(initCtx: any, scope: Scope): SigilValue {
		const name = (initCtx.children ?? [])[0]?.getText?.() ?? "";
		const target = this.lookup(name, scope);
		if (!(target instanceof ClassValue)) throw new SigilThrow(`${name} 不是结构体类型`, "type");
		const inst = new InstanceValue(target);
		for (const f of kids(initCtx, "StructFieldInitContext")) {
			const field = (f.children ?? [])[0]?.getText?.() ?? "";
			inst.fields.set(field, this.evExpr(kid(f, "ExprContext"), scope));
		}
		return inst;
	}

	// 控制流
	private evalIf(ifCtx: any, scope: Scope): SigilValue {
		const exprs = kids(ifCtx, "ExprContext");
		const blocks = kids(ifCtx, "BlockContext");
		for (let i = 0; i < exprs.length; i++) {
			if (this.evExpr(exprs[i], scope).truthy()) return this.evBlock(blocks[i], scope, false);
		}
		if (blocks.length > exprs.length) return this.evBlock(blocks[blocks.length - 1], scope, false);
		return NULL;
	}

	private evalWhile(w: any, scope: Scope): SigilValue {
		const cond = kid(w, "ExprContext");
		const blocks = kids(w, "BlockContext");
		let value: SigilValue = NULL;
		let broke = false;
		while (this.evExpr(cond, scope).truthy()) {
			try {
				value = this.evBlock(blocks[0], scope, false);
			} catch (e) {
				if (e instanceof BreakSignal) {
					broke = true;
					break;
				}
				if (e instanceof ContinueSignal) continue;
				throw e;
			}
		}
		if (!broke && blocks[1]) return this.evBlock(blocks[1], scope, false);
		return value;
	}

	private evalDoWhile(d: any, scope: Scope): SigilValue {
		const cond = kid(d, "ExprContext");
		const blocks = kids(d, "BlockContext");
		let value: SigilValue = NULL;
		let broke = false;
		do {
			try {
				value = this.evBlock(blocks[0], scope, false);
			} catch (e) {
				if (e instanceof BreakSignal) {
					broke = true;
					break;
				}
				if (e instanceof ContinueSignal) continue;
				throw e;
			}
		} while (this.evExpr(cond, scope).truthy());
		if (!broke && blocks[1]) return this.evBlock(blocks[1], scope, false);
		return value;
	}

	private evalFor(f: any, scope: Scope): SigilValue {
		const exprs = kids(f, "ExprContext");
		const blocks = kids(f, "BlockContext");
		const init = exprs[0];
		const cond = exprs[1];
		const step = exprs[2];
		if (init) this.evExpr(init, scope);
		let value: SigilValue = NULL;
		let broke = false;
		while (!cond || this.evExpr(cond, scope).truthy()) {
			try {
				value = this.evBlock(blocks[0], scope, false);
			} catch (e) {
				if (e instanceof BreakSignal) {
					broke = true;
					break;
				}
				if (!(e instanceof ContinueSignal)) throw e;
			}
			if (step) this.evExpr(step, scope);
		}
		if (!broke && blocks[1]) return this.evBlock(blocks[1], scope, false);
		return value;
	}

	private evalForeach(fe: any, scope: Scope): SigilValue {
		const names = kids(kid(fe, "VarListContext"), "VarContext").map((v) => kid(v, "NameContext").getText());
		const items = iterate(this.evExpr(kid(fe, "ExprContext"), scope));
		const blocks = kids(fe, "BlockContext");
		let value: SigilValue = NULL;
		let broke = false;
		for (const item of items) {
			const pair =
				item instanceof TupleValue || item instanceof ListValue ? item.items : null;
			if (names.length === 2 && pair && pair.length === 2) {
				scope.declare(names[0]!, pair[0]!);
				scope.declare(names[1]!, pair[1]!);
			} else scope.declare(names[0]!, item);
			try {
				value = this.evBlock(blocks[0], scope, false);
			} catch (e) {
				if (e instanceof BreakSignal) {
					broke = true;
					break;
				}
				if (e instanceof ContinueSignal) continue;
				throw e;
			}
		}
		if (!broke && blocks[1]) return this.evBlock(blocks[1], scope, false);
		return value;
	}

	private jumpLabel(exprCtx: any): string | number | null {
		const label = kid(exprCtx, "JumpLabelContext");
		if (!label) return null;
		const numberTok = kids(label, "NUMBER")[0] ?? (label.children ?? []).find((c: any) => c.getText?.().match?.(/^\d+$/));
		if (numberTok) return Number(numberTok.getText());
		const ident = (label.children ?? []).find((c: any) => /^[^\d\W]\w*$/u.test(c.getText?.() ?? ""));
		return ident ? ident.getText() : null;
	}

	private evalTry(t: any, scope: Scope): SigilValue {
		const blocks = kids(t, "BlockContext");
		const KEYWORDS = new Set(["try", "catch", "finally"]);
		const idents = (t.children ?? []).filter((c: any) => {
			const text = c.getText?.() ?? "";
			return /^[A-Za-z_][A-Za-z0-9_]*$/.test(text) && !KEYWORDS.has(text);
		});
		try {
			return this.evBlock(blocks[0], scope, false);
		} catch (e) {
			if (!(e instanceof SigilThrow)) throw e;
			const hasCatch = (t.children ?? []).some((c: any) => c.getText?.() === "catch");
			if (!hasCatch) throw e;
			const catchBlock = blocks[1] ?? blocks[0];
			const inner = scope.child("catch");
			if (idents[0]) inner.declare(idents[0].getText(), this.errorValue(e));
			return this.evBlock(catchBlock, inner, false);
		} finally {
			const hasFinally = (t.children ?? []).some((c: any) => c.getText?.() === "finally");
			if (hasFinally) this.evBlock(blocks[blocks.length - 1], scope, false);
		}
	}

	private errorValue(e: SigilThrow): SigilValue {
		const dict = new DictValue();
		dict.set(new StringValue("message"), new StringValue(e.message));
		dict.set(new StringValue("kind"), new StringValue(e.kind));
		dict.set(new StringValue("value"), (e.payload as SigilValue) ?? NULL);
		return dict;
	}

	private evalSwitch(sw: any, scope: Scope): SigilValue {
		const subject = this.evExpr(kid(sw, "ExprContext"), scope);
		for (const clause of kids(sw, "SwitchClauseContext")) {
			const head = (clause.children ?? [])[0]?.getText?.() ?? "";
			if (head !== "default") {
				const caseExpr = kid(clause, "ExprContext");
				if (caseExpr && !this.evExpr(caseExpr, scope).equals(subject)) continue;
			}
			let last: SigilValue = NULL;
			for (const st of kids(clause, "StatementContext")) last = this.evExpr(kid(st, "ExprContext"), scope);
			return last;
		}
		return NULL;
	}

	// 宿主接口
	private evalExport(exportCtx: any, scope: Scope): SigilValue {
		const name = kid(exportCtx, "ExportNameContext").getText();
		const argsCtx = kid(exportCtx, "CallArgsContext");
		if (!argsCtx) return this.host.call(name, [], new Map());
		const { pos, named } = this.evalArgs(argsCtx, scope);
		return this.host.call(name, pos, named);
	}

	private evalTrigger(t: any, scope: Scope): SigilValue {
		const name = kid(t, "ExportNameContext").getText();
		const names = kids(kid(t, "VarListContext"), "VarContext").map((v) => kid(v, "NameContext").getText());
		const body = kid(t, "BlockContext");
		const self = this;
		this.host.on(name, (pos) => {
			const local = scope.child("trigger");
			names.forEach((n, i) => local.declare(n, pos[i] ?? NULL));
			self.evBlock(body, local, false);
		});
		return NULL;
	}

	// 工具
	private evalLiteral(lit: any): SigilValue {
		const text = lit.getText();
		if (text === "true") return bool(true);
		if (text === "false") return bool(false);
		if (text === "null") return NULL;
		if (/^[+-]?(\d|\.)/.test(text)) return num(Number(text));
		return this.stringValue(text);
	}

	private lookup(name: string, scope: Scope): SigilValue {
		const binding = scope.lookup(name);
		if (binding) return binding.value;
		// 方法里裸写字段名：隐式 self
		const self = scope.lookup("self");
		if (self && self.value instanceof InstanceValue) {
			const field = self.value.fields.get(name);
			if (field) return field;
			const method = self.value.cls.lookupMethod(name);
			if (method instanceof FunctionValue) return method.bind(self.value);
		}
		throw new SigilThrow(`未定义的变量 ${name}`, "runtime", `未定义的变量 ${name}`);
	}
}

function kidText(ctx: any, rule: string): string {
	const found = (ctx?.children ?? []).find((c: any) => ctxName(c) === rule);
	return found ? found.getText() : "";
}

function unescape(body: string): string {
	return body.replace(/\\(['"`\\nt])/g, (_m, ch: string) => (ch === "n" ? "\n" : ch === "t" ? "\t" : ch));
}
