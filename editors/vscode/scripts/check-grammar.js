/** 语法高亮自检：用 vscode-textmate 真实分词一遍 examples，确认关键 scope 命中。
 *  用法：node editors/vscode/scripts/check-grammar.js（需先 npm install）*/
const fs = require("fs");
const path = require("path");
const vsctm = require("vscode-textmate");
const oniguruma = require("vscode-oniguruma");

const wasmBin = fs.readFileSync(path.join(__dirname, "../node_modules/vscode-oniguruma/release/onig.wasm")).buffer;
const onigLib = oniguruma.loadWASM(wasmBin).then(() => ({
  createOnigScanner: (s) => new oniguruma.OnigScanner(s),
  createOnigString: (s) => new oniguruma.OnigString(s),
}));

const registry = new vsctm.Registry({
  onigLib,
  loadGrammar: async (scope) => {
    if (scope === "source.sigil")
      return vsctm.parseRawGrammar(fs.readFileSync(path.join(__dirname, "../syntaxes/sigil.tmLanguage.json"), "utf8"), "sigil.tmLanguage.json");
    if (scope === "source.sigil.header")
      return vsctm.parseRawGrammar(fs.readFileSync(path.join(__dirname, "../syntaxes/sigil-header.tmLanguage.json"), "utf8"), "sigil-header.tmLanguage.json");
    return null;
  },
});

(async () => {
  const grammar = await registry.loadGrammar("source.sigil");
  const src = fs.readFileSync(path.join(__dirname, "../../../examples/hello.sig"), "utf8").split("\n");
  const found = new Map();
  let stack = vsctm.INITIAL;
  for (const line of src) {
    const r = grammar.tokenizeLine(line, stack);
    stack = r.ruleStack;
    for (const t of r.tokens) {
      const text = line.slice(t.startIndex, t.endIndex).trim();
      if (!text) continue;
      for (const scope of t.scopes.slice(1)) found.set(scope + " :: " + text, true);
    }
  }
  const wanted = [/keyword\.control/, /keyword\.other/, /variable\.language\.magic/, /entity\.name\.function\.export/, /string\.quoted/, /comment\./, /constant\.numeric/, /storage\.type/];
  let ok = 0, bad = 0;
  for (const key of found.keys()) {
    if (wanted.some((re) => re.test(key.split(" :: ")[0]))) { console.log("  ✓", key); ok++; }
  }
  console.log(`\n命中 ${ok} 类 token`);
  if (!ok) { console.log("✗ 没有命中任何期望的 scope"); process.exit(1); }

  // 头文件
  const hg = await registry.loadGrammar("source.sigil.header");
  const hsrc = fs.readFileSync(path.join(__dirname, "../../../examples/qq.sigh"), "utf8").split("\n");
  let hstack = vsctm.INITIAL, hok = 0;
  for (const line of hsrc) {
    const r = hg.tokenizeLine(line, hstack);
    hstack = r.ruleStack;
    for (const t of r.tokens) {
      const sc = t.scopes.slice(1);
      if (sc.some((s) => /namespace|export|support\.type/.test(s))) hok++;
    }
  }
  console.log(`头文件命中 ${hok} 个 token`);
  if (hok === 0) process.exit(1);
})();
