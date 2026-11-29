import { Interpreter, createDemoHost } from "./dist/index.js";
const it = new Interpreter(createDemoHost());
console.log("has visitProgram:", typeof it.visitProgram);
const v = it.run("1 + 1");
console.log("value:", v.constructor.name, v.str());
