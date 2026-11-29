import SigilCore from "./dist/parser/SigilCore.js";
const names = SigilCore.ruleNames;
console.log("len:", names.length);
console.log("58:", names[58]);
console.log("indexOf expr:", names.indexOf("expr"));
console.log("indexOf statement:", names.indexOf("statement"));
console.log(names.slice(55, 62));
