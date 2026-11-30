/**
 * 运行支持：定位解释器、执行脚本（文件 / 选中片段）、停止、构建。
 * 输出写到 OutputChannel（"Sigil"），错误首行额外弹一次提示。
 */
import * as vscode from "vscode";
import * as cp from "child_process";
import * as fs from "fs";
import * as os from "os";
import * as path from "path";

let output: vscode.OutputChannel | undefined;
let running: cp.ChildProcess | undefined;

export function getOutput(): vscode.OutputChannel {
	if (!output) output = vscode.window.createOutputChannel("Sigil");
	return output;
}

function cfg() {
	return vscode.workspace.getConfiguration("sigil");
}

/** 依次尝试：配置 → 工作区 build 产物 → PATH */
export function findInterpreter(): { cmd: string; source: string } {
	const configured = (cfg().get<string>("interpreterPath") ?? "").trim();
	if (configured) return { cmd: configured, source: "sigil.interpreterPath" };

	const candidates = ["build/sigil-cpp", "build/sigil-cpp.exe", "build/sigil", "build/sigil.exe", "sigil-cpp", "sigil"];
	for (const folder of vscode.workspace.workspaceFolders ?? []) {
		for (const rel of candidates) {
			const p = path.join(folder.uri.fsPath, rel);
			if (fs.existsSync(p)) return { cmd: p, source: "工作区 " + rel };
		}
	}
	return { cmd: "sigil-cpp", source: "PATH" };
}

function setRunning(value: boolean) {
	void vscode.commands.executeCommand("setContext", "sigil.running", value);
}

function splitArgs(text: string): string[] {
	const out: string[] = [];
	const re = /"([^"]*)"|'([^']*)'|(\S+)/g;
	let m: RegExpExecArray | null;
	while ((m = re.exec(text)) !== null) out.push(m[1] ?? m[2] ?? m[3]);
	return out;
}

/** 真正执行；sourceFile 是磁盘上的脚本路径 */
function execute(file: string, args: string[], cwd: string, label: string) {
	if (running) {
		void vscode.window.showWarningMessage("Sigil 脚本还在运行，先停止再启动。", "停止").then((pick) => {
			if (pick) stop();
		});
		return;
	}
	const { cmd, source } = findInterpreter();
	const out = getOutput();
	if (cfg().get<boolean>("clearOutputOnRun", true)) out.clear();
	out.show(true);

	const extra = cfg().get<string[]>("defaultArgs", []) ?? [];
	const fullArgs = [file, ...extra, ...args];
	out.appendLine(`> ${cmd} ${fullArgs.map((a) => (/\s/.test(a) ? JSON.stringify(a) : a)).join(" ")}`);
	out.appendLine(`  （解释器来源：${source}）`);

	let proc: cp.ChildProcess;
	try {
		proc = cp.spawn(cmd, fullArgs, { cwd });
	} catch (e) {
		out.appendLine(`启动失败：${String(e)}`);
		void vscode.window.showErrorMessage(`Sigil：启动解释器失败（${cmd}）。可在设置里指定 sigil.interpreterPath。`);
		return;
	}
	running = proc;
	setRunning(true);

	proc.stdout?.on("data", (d: Buffer) => out.append(d.toString()));
	proc.stderr?.on("data", (d: Buffer) => out.append(d.toString()));

	proc.on("error", (err) => {
		out.appendLine(`启动失败：${err.message}`);
		void vscode.window.showErrorMessage(`Sigil：找不到解释器（${cmd}）。点「构建解释器」或设置 sigil.interpreterPath。`, "构建解释器")
			.then((pick) => { if (pick) void vscode.commands.executeCommand("sigil.build"); });
	});

	proc.on("close", (code) => {
		out.appendLine(`\n[${label} 结束，退出码 ${code ?? "?"}]`);
		if (code && code !== 0) {
			out.appendLine("（退出码非 0：脚本抛错或被信号终止）");
		}
		running = undefined;
		setRunning(false);
	});
}

export function runActiveFile(uri?: vscode.Uri, args: string[] = []) {
	const target = uri ?? vscode.window.activeTextEditor?.document.uri;
	if (!target) {
		void vscode.window.showWarningMessage("Sigil：没有可运行的文件。");
		return;
	}
	const doc = vscode.workspace.textDocuments.find((d) => d.uri.toString() === target.toString());
	if (doc?.isDirty) {
		void vscode.window.showWarningMessage("Sigil：文件有未保存的修改，先保存再运行。", "保存并运行").then(async (pick) => {
			if (!pick) return;
			await doc.save();
			execute(doc.uri.fsPath, args, path.dirname(doc.uri.fsPath), path.basename(doc.uri.fsPath));
		});
		return;
	}
	const fsPath = target.fsPath;
	execute(fsPath, args, path.dirname(fsPath), path.basename(fsPath));
}

export async function runWithArgs(uri?: vscode.Uri) {
	const input = await vscode.window.showInputBox({
		title: "Sigil：运行参数",
		prompt: "空格分隔，可用引号；这些参数会传给 when @main(args)",
		value: "",
	});
	if (input === undefined) return;
	runActiveFile(uri, splitArgs(input));
}

export async function runSelection() {
	const editor = vscode.window.activeTextEditor;
	if (!editor || editor.selection.isEmpty) {
		void vscode.window.showWarningMessage("Sigil：先选中一段代码。");
		return;
	}
	const text = editor.document.getText(editor.selection);
	const tmp = path.join(os.tmpdir(), `sigil-snippet-${Date.now()}.sig`);
	fs.writeFileSync(tmp, text, "utf8");
	// 选中片段没有文件名语义，跑完就删
	execute(tmp, [], path.dirname(editor.document.uri.fsPath), "选中片段");
	setTimeout(() => { try { fs.unlinkSync(tmp); } catch { /* 忽略 */ } }, 30000);
}

export function stop() {
	if (!running) {
		void vscode.window.showInformationMessage("Sigil：当前没有在运行的脚本。");
		return;
	}
	running.kill("SIGTERM");
	getOutput().appendLine("[已发送停止信号]");
	setTimeout(() => {
		if (running) running.kill("SIGKILL");
	}, 2000);
}

/** 调解释器格式化源码；失败返回 null（不破坏文件） */
export function runFormat(source: string, indentWidth: number, useTabs: boolean): Promise<string | null> {
	return new Promise((resolve) => {
		const { cmd } = findInterpreter();
		const args = ["--format", "--indent", String(Math.max(1, indentWidth))];
		if (useTabs) args.push("--tabs");
		const proc = cp.spawn(cmd, args, { stdio: ["pipe", "pipe", "pipe"] });
		let out = "";
		let err = "";
		proc.stdout?.on("data", (d: Buffer) => (out += d.toString()));
		proc.stderr?.on("data", (d: Buffer) => (err += d.toString()));
		proc.on("error", () => resolve(null));
		proc.on("close", (code) => {
			if (code !== 0 || !out.trim() || err.trim()) resolve(null);
			else resolve(out);
		});
		proc.stdin?.end(source);
	});
}

/** 在工作区跑 cmake 构建解释器（需要 src/CMakeLists.txt） */
export function build() {
	const folder = vscode.workspace.workspaceFolders?.[0];
	if (!folder) {
		void vscode.window.showWarningMessage("Sigil：先打开 Sigil 仓库目录。");
		return;
	}
	const root = folder.uri.fsPath;
	if (!fs.existsSync(path.join(root, "src", "CMakeLists.txt"))) {
		void vscode.window.showWarningMessage("Sigil：没找到 src/CMakeLists.txt，构建命令不适用。");
		return;
	}
	const term = vscode.window.createTerminal({ name: "Sigil 构建", cwd: root });
	term.show();
	term.sendText("cmake -S src -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j8", true);
}
