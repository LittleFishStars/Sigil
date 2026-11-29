import { CharStreams, CommonTokenStream } from "antlr4";
import SigilCore from "./dist/parser/SigilCore.js";
import SigilLexer from "./dist/parser/SigilLexer.js";
import { Interpreter, createDemoHost } from "./dist/index.js";

const it = new Interpreter(createDemoHost());
// 直接从外部走一遍 kids 的等效逻辑
const parser = new SigilCore(new CommonTokenStream(new SigilLexer(CharStreams.fromString("1 + 1"))));
parser.removeErrorListeners();
const prog = parser.program();
const idx = SigilCore.ruleNames.indexOf("statement");
console.log("statement idx:", idx, "children:", prog.children.map(c => [c.constructor.name, c.ruleIndex]));

// 看 visitProgram 内部到底拿到什么
const orig = it.visitProgram;
it.visitProgram = (ctx) => {
  console.log("children:", ctx.children.map(c => [c.constructor.name, c.ruleIndex]));
  return orig.call(it, ctx);
};
console.log("value:", it.run("1 + 1").str());
