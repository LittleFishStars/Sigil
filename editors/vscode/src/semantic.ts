/**
 * 语义高亮：不在编辑器里用正则猜，而是把源码交给 Sigil 解释器
 * （`sigil-cpp --tokens`，走完整 ANTLR 词法 + 语法分析）拿回 token 流，
 * 再转成 VS Code 的 semantic tokens。
 */
import * as vscode from "vscode";
import * as cp from "child_process";
import { findInterpreter } from "./runner";

/** legend 顺序必须与 C++ 输出的类别一一对应 */
const TOKEN_TYPES = [
	"keyword", "string", "number", "comment", "doctag", "operator",
	"punctuation", "function", "export", "type", "variable", "property", "magic",
];
const INDEX = new Map(TOKEN_TYPES.map((t, i) => [t, i]));

export const legend = new vscode.SemanticTokensLegend(TOKEN_TYPES, []);

interface RawToken {
	offset: number;
	length: number;
	kind: string;
}

/** 字节偏移 → 行/列（VS Code 用 UTF-16 列，C++ 给的是 UTF-8 字节偏移） */
function buildOffsetMap(text: string) {
	const bytes = Buffer.byteLength(text, "utf8");
	const lineAt = new Int32Array(bytes + 1);
	const colAt = new Int32Array(bytes + 1);
	let line = 0;
	let col = 0;
	let at = 0;
	for (const ch of text) {
		const n = Buffer.byteLength(ch, "utf8");
		for (let i = 0; i < n; i++) {
			lineAt[at + i] = line;
			colAt[at + i] = col;
		}
		if (ch === "\n") {
			line++;
			col = 0;
		} else {
			col += ch.length;
		}
		at += n;
	}
	lineAt[bytes] = line;
	colAt[bytes] = col;
	return { lineAt, colAt };
}

function runTokens(source: string, headerMode: boolean): Promise<RawToken[]> {
	return new Promise((resolve) => {
		const { cmd } = findInterpreter();
		const proc = cp.spawn(cmd, [headerMode ? "--tokens-header" : "--tokens"], { stdio: ["pipe", "pipe", "pipe"] });
		let out = "";
		proc.stdout?.on("data", (d: Buffer) => (out += d.toString()));
		proc.on("error", () => resolve([]));
		proc.on("close", () => {
			const tokens: RawToken[] = [];
			for (const line of out.split("\n")) {
				const parts = line.trim().split(/\s+/);
				if (parts.length !== 3) continue;
				const [offset, length, kind] = [Number(parts[0]), Number(parts[1]), parts[2]];
				if (!Number.isFinite(offset) || !Number.isFinite(length) || !INDEX.has(kind)) continue;
				tokens.push({ offset, length, kind });
			}
			resolve(tokens);
		});
		proc.stdin?.end(source);
	});
}

export class SigilSemanticTokensProvider implements vscode.DocumentSemanticTokensProvider {
	private cache = new Map<string, { version: number; data: vscode.SemanticTokens }>();

	async provideDocumentSemanticTokens(
		document: vscode.TextDocument,
		_token: vscode.CancellationToken,
	): Promise<vscode.SemanticTokens | null> {
		const key = document.uri.toString();
		const hit = this.cache.get(key);
		if (hit && hit.version === document.version) return hit.data;

		const text = document.getText();
		const headerMode = document.languageId === "sigil-header";
		const raw = await runTokens(text, headerMode);
		if (!raw.length) return null; // 拿不到解释器就让 TextMate 兜底

		const { lineAt, colAt } = buildOffsetMap(text);
		const builder = new vscode.SemanticTokensBuilder(legend);
		let lastLine = -1;
		let lastEnd = -1;
		for (const t of raw) {
			const off = Math.min(t.offset, lineAt.length - 1);
			const endOff = Math.min(t.offset + t.length, lineAt.length - 1);
			const line = lineAt[off];
			const col = colAt[off];
			if (line !== lastLine) {
				lastLine = line;
				lastEnd = -1;
			}
			// 同一行内不重叠：重叠才算丢弃，紧贴（col == lastEnd）是合法的相邻 token，
			// 之前写成 <= 会把 "(text" 这种紧贴组合的第一个参数丢掉，回退成 TextMate 颜色
			if (col < lastEnd) continue;
			const len = lineAt[endOff] === line ? Math.max(1, colAt[endOff] - col) : 1;
			builder.push(line, col, len, INDEX.get(t.kind)!, 0);
			lastEnd = col + len;
		}
		const data = builder.build();
		this.cache.set(key, { version: document.version, data });
		return data;
	}

	onDidChangeSemanticTokens?: vscode.Event<void>;
}
