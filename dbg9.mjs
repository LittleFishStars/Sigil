import { CharStreams, CommonTokenStream } from "antlr4";
import SigilCore from "./dist/parser/SigilCore.js";
import SigilLexer from "./dist/parser/SigilLexer.js";
const parse = (src) => { const p = new SigilCore(new CommonTokenStream(new SigilLexer(CharStreams.fromString(src)))); p.removeErrorListeners(); return p.program(); };

const tree = parse("enum { A = 1, B };");
const enumCtx = tree.children[0].children[0].children[0].children[0].children[0];
console.log("enum children:", enumCtx.constructor.name, enumCtx.children.map(c => [c.constructor.name, c.ruleIndex, c.getText()]));
const item = enumCtx.children.find(c => c.constructor.name === "EnumItemContext") ?? enumCtx.children[0];
console.log("item:", item?.constructor.name, item?.children?.map(c => [c.constructor.name, c.getText()]));

const t2 = parse("try { throw 'x'; } catch (e) { 1; };");
const tryCtx = t2.children[0].children[0].children[0].children[0].children[0];
console.log("try children:", tryCtx?.children?.map(c => [c.constructor.name, c.getText()]));
