/**
 * Sigil 插件：语法高亮由 TextMate 语法提供，这里只做补全（以及轻量 hover）。
 * 补全来源：语言关键字、37 个魔法名、内置导出、当前文档里定义的名字、头文件里的类型。
 */
import * as vscode from "vscode";
import * as fs from "fs";
import * as cp from "child_process";
import { findInterpreter } from "./runner";
import { build, runActiveFile, runSelection, runWithArgs, stop } from "./runner";
import { SigilSemanticTokensProvider, legend } from "./semantic";
import { SigilFormatterProvider } from "./formatter";

const KEYWORDS: Array<[string, string, string?]> = [
	["let", "声明变量（可只声明不赋值）", "let ${1:name} = ${2:value};"],
	["const", "声明常量（必须初始化）", "const ${1:NAME} = ${2:value};"],
	["fun", "定义函数", "let ${1:name} = fun (${2:x}) { ${3:x} };"],
	["class", "定义类", "let ${1:Name} = class (Object) { ${2} };"],
	["enum", "枚举", "let ${1:Name} = enum { ${2:A}, ${3:B} };"],
	["struct", "结构体", "let ${1:Name} = struct { ${2:x}: ${3:Number}; };"],
	["if", "条件（本身是表达式，有值）", "if ${1:cond} { ${2:1} } else { ${3:0} }"],
	["else", "else / else if"],
	["while", "while 循环（支持 else）", "while ${1:cond} { ${2} } else { ${3} };"],
	["do", "do { } while 条件", "do { ${1} } while ${2:cond};"],
	["for", "三段式循环", "for let ${1:i} = 0; ${1:i} < ${2:n}; ${1:i}++ { ${3} };"],
	["foreach", "遍历", "foreach ${1:v} in ${2:list} { ${3} };"],
	["in", "成员判断 / foreach 分隔符"],
	["is", "类型判断：x is Number（右侧是类型名）"],
	["break", "跳出循环，可带 <标签> 或 <层号>"],
	["continue", "进入下一轮，可带 <标签> 或 <层号>"],
	["switch", "分支", "switch ${1:x} { case ${2:1}: ${3}; default: ${4}; };"],
	["case", "switch 分支"],
	["default", "switch 默认分支"],
	["try", "异常处理", "try { ${1} } catch (e) { ${2} } finally { ${3} };"],
	["catch", "捕获：catch (e) { }"],
	["finally", "无论是否抛错都执行"],
	["throw", "抛出错误值", "throw ${1:'boom'};"],
	["when", "触发器", "when @${1:name}(${2}) { ${3} };"],
	["import", "导入并返回目标程序的值", "let ${1:mod} = import '${2:lib.sig}';"],
	["include", "引入头文件（.sigh）", "include '${1:qq.sigh}';"],
	["return", "返回值", "return ${1:value};"],
	["true", "布尔真"],
	["false", "布尔假"],
	["null", "空值（类型 Void）"],
];

const MAGIC_NAMES = [
	"add", "sub", "mul", "div", "idiv", "mod", "pmod", "pow",
	"band", "bor", "bxor", "bnot", "shl", "shr", "ushr",
	"neg", "not", "and", "or",
	"eq", "seq", "ne", "lt", "le", "gt", "ge",
	"contains", "getitem", "setitem", "len", "call",
	"iter", "next", "str", "bool", "hash", "init",
];

const BUILTINS: Array<[string, string]> = [
	["@print", "内置：打印到标准输出"],
	["@log", "内置：带 [log] 前缀的输出"],
	["@reply", "内置：带 [reply] 前缀的输出"],
	["@quit", "内置：立即结束程序"],
	["@main", "内置：程序入口（when @main(args) { }）"],
];

/** 从整篇文档里扫出用户定义的名字 */
function collectSymbols(text: string): Map<string, vscode.CompletionItemKind> {
	const out = new Map<string, vscode.CompletionItemKind>();
	const re = /\b(let|const|fun|class|enum|struct)\s+([A-Za-z_][A-Za-z0-9_]*)/g;
	let m: RegExpExecArray | null;
	while ((m = re.exec(text)) !== null) {
		const kind =
			m[1] === "class" || m[1] === "enum" || m[1] === "struct"
				? vscode.CompletionItemKind.Class
				: m[1] === "fun"
					? vscode.CompletionItemKind.Function
					: vscode.CompletionItemKind.Variable;
		out.set(m[2], kind);
	}
	// 魔法名定义的成员（$add$ 等）也算符号
	const magicDef = /\b(\$[a-z]+\$)\s*=/g;
	while ((m = magicDef.exec(text)) !== null) out.set(m[1], vscode.CompletionItemKind.Method);
	return out;
}

/** 头文件里的声明：~@ 触发器 / @ 导出 */
interface HeaderDecl {
	name: string;
	isTrigger: boolean;
	params: string[];
	returns?: string;
	summary?: string;
	paramDocs?: Record<string, string>;
}

/** 解析 .sigh 内容（轻量正则，不调解释器；语法容错） */
export function parseHeaderDecls(text: string): HeaderDecl[] {
	const out: HeaderDecl[] = [];
	const re = /^[ \t]*(~?)@([A-Za-z_][A-Za-z0-9_.]*)[ \t]*\(([^)]*)\)[ \t]*(?:->[ \t]*([A-Za-z_][A-Za-z0-9_.]*))?[ \t]*;/gm;
	while (true) {
		const m = re.exec(text);
		if (m === null) break;
		const params = m[3]
			.split(",")
			.map((part) => part.trim())
			.filter(Boolean)
			.map((part) => part.split(":")[0].trim());
		out.push({ name: m[2], isTrigger: m[1] === "~", params, returns: m[4] });
	}
	return out;
}

/** 用解释器的 --header-docs 解析 .sigh（含 /// 文档注释）；失败回退纯正则 */
export function headerDocs(fsPath: string): HeaderDecl[] {
	try {
		const { cmd } = findInterpreter();
		const out = cp.execFileSync(cmd, ["--header-docs", fsPath], { encoding: "utf8", timeout: 5000 });
		return JSON.parse(out) as HeaderDecl[];
	} catch {
		return parseHeaderDecls(fs.readFileSync(fsPath, "utf8"));
	}
}

/** 找出脚本 include 的头文件并读回声明；找不到文件就静默跳过 */
export function resolveIncludes(document: vscode.TextDocument): HeaderDecl[] {
	const text = document.getText();
	const decls: HeaderDecl[] = [];
	const seenFiles = new Set<string>();
	const includeRe = /\binclude\s+(?:'([^']+)'|"([^"]+)")/g;
	const baseDir = document.uri.path.replace(/\/[^/]*$/, "");
	while (true) {
		const m = includeRe.exec(text);
		if (m === null) break;
		const rel = m[1] ?? m[2];
		if (rel === undefined || rel.length === 0) continue;
		// 相对脚本目录；也试工作区根
		const candidates = [vscode.Uri.file(`${baseDir}/${rel}`)];
		const root = vscode.workspace.getWorkspaceFolder(document.uri);
		if (root) candidates.push(vscode.Uri.joinPath(root.uri, rel));
		// 纯文件名再兜底搜一次打开的头文件编辑器
		for (const uri of candidates) {
			const key = uri.toString();
			if (seenFiles.has(key)) continue;
			seenFiles.add(key);
			try {
				// 未保存的编辑器内容 → 用磁盘上的文件走 --header-docs（带 /// 文档）
				const saved = fs.readFileSync(uri.fsPath, "utf8");
				const openDoc = vscode.workspace.textDocuments.find((d) => d.uri.toString() === key);
				if (openDoc && openDoc.isDirty) {
					decls.push(...parseHeaderDecls(openDoc.getText())); // 脏内容用正则（无文档）
				} else {
					decls.push(...headerDocs(uri.fsPath));
				}
				break;
			} catch {
				// 文件不存在，试下一个候选
			}
		}
		// 最后兜底：当前已打开的任意 .sigh（同名匹配）
		for (const doc of vscode.workspace.textDocuments) {
			if (doc.languageId !== "sigil-header") continue;
			const key = doc.uri.toString();
			if (seenFiles.has(key)) continue;
			if (!doc.uri.fsPath.endsWith(rel)) continue;
			seenFiles.add(key);
			decls.push(...parseHeaderDecls(doc.getText()));
			break;
		}
	}
	return decls;
}

class SigilCompletionProvider implements vscode.CompletionItemProvider {
	provideCompletionItems(document: vscode.TextDocument, position: vscode.Position) {
		const linePrefix = document.lineAt(position).text.slice(0, position.character);
		const items: vscode.CompletionItem[] = [];
		const seen = new Set<string>();

		const push = (
			label: string,
			kind: vscode.CompletionItemKind,
			detail?: string,
			doc?: string,
			sortGroup = "2",
			insert?: string,
			filterText?: string,
		) => {
			if (seen.has(label)) return;
			seen.add(label);
			const item = new vscode.CompletionItem(label, kind);
			item.detail = detail;
			item.sortText = sortGroup + label; // 关键字排最前，变量/内置其次
			// label 里的 ~@ 前缀会干扰 VS Code 的模糊过滤（打 @g 时 ~@get_message 匹配不上），
			// 用纯名字做过滤键：打 @g → "g" 对 "get_message" 稳定命中
			if (filterText !== undefined) item.filterText = filterText;
			// VS Code 的替换范围只覆盖 @ 后面的单词；label 带 @ 前缀时必须显式给插入文本，
			// 否则回车应用会变成 @@名字
			if (insert !== undefined) item.insertText = new vscode.SnippetString(insert);
			if (doc) item.documentation = new vscode.MarkdownString(doc);
			items.push(item);
		};

		// 1) 刚打了 @：内置导出 + include 头文件里的声明 + 本文档声明
		if (/@[A-Za-z_]*$/.test(linePrefix)) {
			for (const [name, doc] of BUILTINS) push(name, vscode.CompletionItemKind.Function, "内置导出", doc, "1");
			// include 的头文件（含未保存的编辑器内容）
			const describe = (decl: HeaderDecl): { detail: string; doc?: string } => {
				const sig = decl.isTrigger ? `触发器 (${decl.params.join(", ")})` : `(${decl.params.join(", ")}) -> ${decl.returns ?? "null"}`;
				const lines: string[] = [];
				if (decl.summary) lines.push(decl.summary);
				for (const [k, v] of Object.entries(decl.paramDocs ?? {})) lines.push(`- **${k}**：${v}`);
				return { detail: sig, doc: lines.length ? lines.join("\n\n") : undefined };
			};
			for (const decl of resolveIncludes(document)) {
				const label = decl.isTrigger ? `~@${decl.name}` : `@${decl.name}`;
				// 触发器：插入名字 + 全部参数占位（形参按位置绑定，参数名就是脚本里的变量名）
				const ph = decl.params.map((pr, i) => "${" + (i + 1) + ":" + pr + "}").join(", ");
				const insert = decl.isTrigger ? `${decl.name}(${ph}) {$0}` : decl.name;
				const { detail, doc } = describe(decl);
				push(label, vscode.CompletionItemKind.Function, detail, doc, "1", insert, decl.name);
			}
			// 本文档里的声明（头文件编辑器自身）
			const headerRe = /(~?)@([A-Za-z_][A-Za-z0-9_.]*)\s*\(([^)]*)\)\s*(?:->\s*([A-Za-z_][A-Za-z0-9_.]*))?\s*;/g;
			const text = document.getText();
			let m: RegExpExecArray | null;
			while ((m = headerRe.exec(text)) !== null) {
				const isTrigger = m[1] === "~";
				const ps = m[3].split(",").map((x) => x.trim()).filter(Boolean).map((x) => x.split(":")[0].trim());
				const ph = ps.map((pr, i) => "${" + (i + 1) + ":" + pr + "}").join(", ");
				const insert = isTrigger ? `${m[2]}(${ph}) {$0}` : m[2];
				push(
					`${m[1]}@${m[2]}`,
					vscode.CompletionItemKind.Function,
					"文档内声明",
					isTrigger ? `触发器：(${ps.join(", ")})` : `(${ps.join(", ")}) -> ${m[4] ?? "null"}`,
					"1",
					insert,
					m[2],
				);
			}
			return new vscode.CompletionList(items, false);
		}

		// 2) 刚打了 $：魔法名
		if (/\$[A-Za-z]*$/.test(linePrefix)) {
			const opt = vscode.workspace.getConfiguration("editor").get<boolean>("suggest.snippets", true);
			void opt;
			for (const name of MAGIC_NAMES) push(`$${name}$`, vscode.CompletionItemKind.Constant, "魔法名（运算符重载）");
			return new vscode.CompletionList(items, false);
		}

		// 3) 普通补全：关键字 + 文档符号 + 内置
		for (const [kw, doc, template] of KEYWORDS) {
			if (template) {
				if (seen.has(kw)) continue;
				seen.add(kw);
				const item = new vscode.CompletionItem(kw, vscode.CompletionItemKind.Snippet);
				item.insertText = new vscode.SnippetString(template);
				item.detail = "关键字 / 片段";
				item.sortText = "0" + kw;
				item.documentation = new vscode.MarkdownString(doc);
				items.push(item);
			} else {
				push(kw, vscode.CompletionItemKind.Keyword, "关键字", doc, "0");
			}
		}
		for (const [name, kind] of collectSymbols(document.getText())) push(name, kind, "本文档定义", undefined, "1");
		for (const [name, doc] of BUILTINS) push(name, vscode.CompletionItemKind.Function, "内置导出", doc, "1");

		// 头文件（.sigh）：补类型名
		if (document.languageId === "sigil-header") {
			for (const t of ["String", "Number", "Bool", "Tuple", "List", "Dict", "Void", "Object", "Class", "Func", "any"]) {
				push(t, vscode.CompletionItemKind.TypeParameter, "类型名");
			}
		}
		return new vscode.CompletionList(items, false);
	}
}

/** 鼠标悬停：关键字/魔法名/内置导出给一句说明 */
class SigilHoverProvider implements vscode.HoverProvider {
	provideHover(document: vscode.TextDocument, position: vscode.Position) {
		const range = document.getWordRangeAtPosition(position, /[$@]?[A-Za-z_][A-Za-z0-9_]*\$?/);
		if (!range) return undefined;
		const word = document.getText(range);
		const table = new Map<string, string>();
		for (const [k, d] of KEYWORDS) table.set(k, d);
		for (const [k, d] of BUILTINS) table.set(k, d);
		for (const n of MAGIC_NAMES) table.set(`$${n}$`, `魔法名：${n}（在类里实现它即可重载对应运算符）`);
		const doc = table.get(word);
		if (doc) return new vscode.Hover(new vscode.MarkdownString(`**${word}** — ${doc}`), range);
		// 头文件声明：悬停在 @名字 / ~@名字 上显示 /// 文档
		const line = document.lineAt(position).text;
		const atMatch = /(?:~?@)([A-Za-z_][A-Za-z0-9_.]*)/.exec(line);
		if (atMatch && position.character >= (line.indexOf(atMatch[0]) ?? 0)) {
			const decls = resolveIncludes(document);
			const decl = decls.find((d) => d.name === atMatch[1]);
			if (decl) {
				const md = new vscode.MarkdownString();
				md.appendMarkdown(`**${decl.isTrigger ? "~@" : "@"}${decl.name}**（头文件声明）\n\n`);
				if (decl.summary) md.appendText(decl.summary + "\n\n");
				for (const [k, v] of Object.entries(decl.paramDocs ?? {}))
					md.appendMarkdown(`- **${k}**：${v}\n`);
				return new vscode.Hover(md, document.getWordRangeAtPosition(position));
			}
		}
		return undefined;
	}
}

export function activate(context: vscode.ExtensionContext) {
	const selector: vscode.DocumentSelector = [
		{ language: "sigil", scheme: "*" },
		{ language: "sigil-header", scheme: "*" },
	];
	context.subscriptions.push(
		vscode.languages.registerCompletionItemProvider(selector, new SigilCompletionProvider(), "@", "$", ".", "<"),
		vscode.languages.registerHoverProvider(selector, new SigilHoverProvider()),
		vscode.commands.registerCommand("sigil.run", (uri?: vscode.Uri) => runActiveFile(uri)),
		vscode.commands.registerCommand("sigil.runWithArgs", (uri?: vscode.Uri) => runWithArgs(uri)),
		vscode.commands.registerCommand("sigil.runSelection", () => runSelection()),
		vscode.commands.registerCommand("sigil.stop", () => stop()),
		vscode.commands.registerCommand("sigil.build", () => build()),
		vscode.commands.registerCommand("sigil.format", () =>
			vscode.commands.executeCommand("editor.action.formatDocument"),
		),
		// 语义高亮：由解释器解析后返回 token 流（比 TextMate 正则准确，注释里的代码不会被高亮）
		vscode.languages.registerDocumentSemanticTokensProvider(selector, new SigilSemanticTokensProvider(), legend),
		// 格式化：Shift+Alt+F / 保存时格式化，走 sigil-cpp --format
		vscode.languages.registerDocumentFormattingEditProvider(selector, new SigilFormatterProvider()),
		vscode.languages.registerDocumentRangeFormattingEditProvider(selector, new SigilFormatterProvider()),
	);

	/* 输入即弹候选兜底：若用户的 editor.quickSuggestions 被关掉，就在输入标识符字符后手动触发一次 */
	const qs = vscode.workspace.getConfiguration("editor").get<unknown>("quickSuggestions");
	const qsOn = qs === true || (typeof qs === "object" && qs !== null && (qs as Record<string, string>).other === "on");
	if (!qsOn && typeof vscode.workspace.onDidChangeTextDocument === "function") {
		context.subscriptions.push(
			vscode.workspace.onDidChangeTextDocument((e) => {
				const ed = vscode.window.activeTextEditor;
				if (!ed || ed.document !== e.document) return;
				if (e.contentChanges.length !== 1) return;
				const text = e.contentChanges[0].text;
				if (!/^[A-Za-z_@$]$/.test(text)) return;
				void vscode.commands.executeCommand("editor.action.triggerSuggest");
			}),
		);
	}
}

export function deactivate() {}
