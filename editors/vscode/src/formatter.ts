/**
 * 格式化：交给解释器 `sigil-cpp --format`（词法 + 语法树重排版），
 * 插件只负责把结果作为整篇替换交给 VS Code。
 */
import * as vscode from "vscode";
import { runFormat } from "./runner";

export class SigilFormatterProvider
	implements vscode.DocumentFormattingEditProvider, vscode.DocumentRangeFormattingEditProvider
{
	async provideDocumentFormattingEdits(
		document: vscode.TextDocument,
		options: vscode.FormattingOptions,
	): Promise<vscode.TextEdit[]> {
		return this.format(document, options);
	}

	async provideDocumentRangeFormattingEdits(
		document: vscode.TextDocument,
		_range: vscode.Range,
		options: vscode.FormattingOptions,
	): Promise<vscode.TextEdit[]> {
		// 简化：范围格式化也走整篇（Sigil 的排版是全局的，局部重排容易破坏结构）
		return this.format(document, options);
	}

	private async format(
		document: vscode.TextDocument,
		options: vscode.FormattingOptions,
	): Promise<vscode.TextEdit[]> {
		const source = document.getText();
		const formatted = await runFormat(source, options.tabSize, !options.insertSpaces);
		if (formatted === null || formatted === source) return [];
		const whole = new vscode.Range(document.positionAt(0), document.positionAt(source.length));
		return [vscode.TextEdit.replace(whole, formatted)];
	}
}
