import { CharStreams, CommonTokenStream } from "antlr4";
import SigilCore from "./dist/parser/SigilCore.js";
import SigilLexer from "./dist/parser/SigilLexer.js";
import { Interpreter, createDemoHost } from "./dist/index.js";

const it = new Interpreter(createDemoHost());
const parser = new SigilCore(new CommonTokenStream(new SigilLexer(CharStreams.fromString("1 + 1"))));
parser.removeErrorListeners();
const prog = parser.program();
const expr = prog.children[0];
console.log("name:", expr.constructor.name, "ruleIndex:", expr.ruleIndex);
try {
  const v = it.dispatch(expr, it.fileScope);
  console.log("dispatch ->", v.str());
} catch (e) { console.log("throw:", e.message); }
