import { CharStreams, CommonTokenStream } from "antlr4";
import SigilCore from "./dist/parser/SigilCore.js";
import SigilLexer from "./dist/parser/SigilLexer.js";
import { Interpreter, createDemoHost } from "./dist/index.js";

const p = new SigilCore(new CommonTokenStream(new SigilLexer(CharStreams.fromString("try { throw 'x'; } catch (e) { e }"))));
p.removeErrorListeners();
const prog = p.program();
let ctx = prog.children[0]?.children?.[0];        // Statement
// 一路往下找 TryExpressionContext
const find = (c, name) => {
  if (!c) return null;
  if (c.constructor.name === name) return c;
  for (const k of c.children ?? []) { const r = find(k, name); if (r) return r; }
  return null;
};
const t = find(prog, "TryExpressionContext");
console.log("children:", t.children.map(c => [c.constructor.name, JSON.stringify(c.getText?.())]));
const v = new Interpreter(createDemoHost());
console.log("blocks:", v.constructor.name);
