import { CharStreams, CommonTokenStream } from "antlr4";
import SigilCore from "./dist/parser/SigilCore.js";
import SigilLexer from "./dist/parser/SigilLexer.js";
import { Interpreter, createDemoHost } from "./dist/index.js";

const parser = new SigilCore(new CommonTokenStream(new SigilLexer(CharStreams.fromString("1 + 1"))));
parser.removeErrorListeners();
const prog = parser.program();
const it = new Interpreter(createDemoHost());
const orig = it.visitProgram;
it.visitProgram = (ctx) => { console.log(">> visitProgram called"); return orig.call(it, ctx); };
const v = it.run("1 + 1");
console.log("run ->", v.str());
