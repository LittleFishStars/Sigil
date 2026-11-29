#!/usr/bin/env node
/** 命令行：node dist/cli.js <file.sig> */
import { readFileSync } from "node:fs";
import { createDemoHost } from "./runtime/builtins.js";
import { Interpreter } from "./runtime/interpreter.js";
import { SigilThrow } from "./runtime/errors.js";

const files = process.argv.slice(2);
if (files.length === 0) {
	console.error("用法: sigil <file.sig>");
	process.exit(2);
}

const host = createDemoHost();
const interp = new Interpreter(host);

try {
	for (const file of files) {
		const source = readFileSync(file, "utf8");
		const value = interp.run(source, file);
		console.log(`// ${file} => ${value.repr()}`);
	}
} catch (e) {
	if (e instanceof SigilThrow) {
		console.error(`[${e.kind}] ${e.message}`);
		process.exit(1);
	}
	throw e;
}
