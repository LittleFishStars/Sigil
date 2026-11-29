import { CharStreams, CommonTokenStream } from "antlr4";
import SigilCore from "./dist/parser/SigilCore.js";
import SigilLexer from "./dist/parser/SigilLexer.js";
const parser = new SigilCore(new CommonTokenStream(new SigilLexer(CharStreams.fromString("1 + 1"))));
parser.removeErrorListeners();
const prog = parser.program();
const expr = prog.children[0];
console.log(JSON.stringify(expr.children.map(c => [c.constructor.name, c.ruleIndex, c.getText?.()]), null, 0));
