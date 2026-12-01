#include "interp.hpp"
#include "SigilCore.h"
#include "SigilLexer.h"
#include "antlr4-runtime.h"
#include <fstream>
#include <sstream>
#include <stdexcept>

using namespace antlr4;

namespace sigil {

namespace {
std::string text(tree::ParseTree *t) { return t ? t->getText() : std::string(); }

std::string unescape(const std::string &body) {
	std::string out;
	for (size_t i = 0; i < body.size(); i++) {
		if (body[i] == '\\' && i + 1 < body.size()) {
			char c = body[++i];
			out += c == 'n' ? '\n' : c == 't' ? '\t' : c;
		} else out += body[i];
	}
	return out;
}

struct StringLiteral {
	std::string body;
	bool raw = false;  // r 前缀：不处理转义
	bool fmt = false;  // f 前缀：处理 {expr} 插值
};

StringLiteral parseStringLiteral(const std::string &raw) {
	StringLiteral out;
	size_t i = 0;
	while (i < raw.size() && (raw[i] == 'r' || raw[i] == 'f')) {
		if (raw[i] == 'r') out.raw = true;
		else out.fmt = true;
		i++;
	}
	if (i >= raw.size()) { out.body = raw; return out; }
	const char quote = raw[i];
	size_t end = raw.size();
	if (end > i && raw[end - 1] == quote) end--;
	out.body = raw.substr(i + 1, end - i - 1);
	if (!out.raw) out.body = unescape(out.body);
	return out;
}

struct CollectingErrorListener : BaseErrorListener {
	std::vector<std::string> errors;
	void syntaxError(Recognizer *, Token *, size_t line, size_t col, const std::string &msg,
	                 RecognitionException *) {
		std::ostringstream os;
		os << line << ":" << col << " " << msg;
		errors.push_back(os.str());
	}
};
} // namespace

Interp::Interp(std::shared_ptr<Host> host, ScopeP sharedGlobals) : host_(std::move(host)) {
	current() = this; // 本线程的"当前 interp"指向自己（后来者覆盖：worker 线程以 worker 为准）
	globals_ = sharedGlobals ? sharedGlobals : std::make_shared<Scope>();
	scope_ = globals_;
	if (sharedGlobals) {
		// 复用已有全局：沿用原来的 Object 类，保证 instanceof 判断一致
		V obj;
		if (globals_->lookup("Object", obj)) {
			if (auto cls = std::dynamic_pointer_cast<ClassV>(obj)) objectClass_ = cls;
		}
		if (!objectClass_) objectClass_ = std::make_shared<ClassV>();
		if (!globals_->has("Object")) globals_->declare("Object", objectClass_, true);
		installBuiltins();
		return;
	}
	installObjectBase();
	installBuiltins();
}

/* 解释器默认提供的外部能力（宿主可覆盖）：
 *   @quit()  立即结束程序
 *   @main    不是普通函数，而是启动触发器：run 结束后若脚本注册了 when @main，
 *            就用运行参数调用它（见 run 末尾）。 */
void Interp::installBuiltins() {
	if (!host_) return;
	if (!host_->exports.contains("quit")) {
		host_->reg("quit", [this](const std::vector<V> &, const std::map<std::string, V> &) -> V {
			quit_ = true;
			throw QuitSignal{};
		});
	}
}

/* 内建根类 Object：实现全部魔法名的默认行为，其它类都继承它。
 * 默认语义参考 Python：$str$ 给类名、$eq$ 比身份、$bool$ 恒真，
 * 其余运算符一律抛「不支持」，子类按需覆盖。 */
void Interp::installObjectBase() {
	objectClass_ = std::make_shared<ClassV>();
	objectClass_->name = "Object";

	auto define = [&](const std::string &name, std::function<V(const std::vector<V> &, V)> impl) {
		objectClass_->fields[name] = vfunc({}, name, true,
			[impl](const std::vector<V> &args, const std::map<std::string, V> &, V self) {
				return impl(args, self);
			});
	};

	// 有默认实现的内建协议
	define("$str$", [](const std::vector<V> &, V self) {
		return vstr("<" + self->typeName() + " 实例>");
	});
	define("$bool$", [](const std::vector<V> &, V) { return vbool(true); });
	define("$eq$", [](const std::vector<V> &args, V self) {
		return vbool(!args.empty() && args[0] == self);
	});
	define("$ne$", [](const std::vector<V> &args, V self) {
		return vbool(args.empty() || args[0] != self);
	});
	define("$hash$", [](const std::vector<V> &, V self) {
		return vnum((double)(uintptr_t)self.get());
	});
	define("$init$", [](const std::vector<V> &, V) { return vnull(); }); // 默认构造什么都不做

	// 其余魔法名：默认不支持，子类覆盖即可
	static const char *unsupported[] = {
		"$add$", "$sub$", "$mul$", "$div$", "$idiv$", "$mod$", "$pmod$", "$pow$",
		"$band$", "$bor$", "$bxor$", "$bnot$", "$shl$", "$shr$", "$ushr$",
		"$neg$", "$not$", "$and$", "$or$",
		"$lt$", "$le$", "$gt$", "$ge$", "$seq$",
		"$contains$", "$getitem$", "$setitem$", "$len$", "$call$",
		"$iter$", "$next$",
	};
	for (auto *name : unsupported) {
		const std::string n = name;
		define(n, [n](const std::vector<V> &, V self) -> V {
			throw SigilThrow{vnull(), ErrKind::Type, self->typeName() + " 不支持 " + n};
		});
	}

	globals_->declare("Object", objectClass_, true);
}

V Interp::eval(tree::ParseTree *t) {
	if (!t) return vnull();
	if (++steps_ > maxSteps_) throw SigilThrow{vnull(), ErrKind::Runtime, "步数超限"};
	try {
		std::any r = visit(t);
		if (!r.has_value()) return vnull();
		return std::any_cast<V>(r);
	} catch (const std::bad_any_cast &) {
		return vnull();
	}
}

V Interp::run(const std::string &source, const std::string &filename,
              const std::vector<std::string> &args) {
	runArgs_ = args;
	if (!filename.empty() && filename != "<source>") {
		const auto pos = filename.find_last_of('/');
		if (pos != std::string::npos) includeDirs.push_back(filename.substr(0, pos));
	}
	quit_ = false;
	inputs_.push_back(std::make_unique<ANTLRInputStream>(source));
	auto &input = *inputs_.back();
	lexers_.push_back(std::make_unique<SigilLexer>(&input));
	auto &lexer = *lexers_.back();
	CollectingErrorListener lexErr;
	lexer.removeErrorListeners();
	lexer.addErrorListener(&lexErr);
	streams_.push_back(std::make_unique<CommonTokenStream>(&lexer));
	auto &tokens = *streams_.back();
	parsers_.push_back(std::make_unique<SigilCore>(&tokens));
	auto &parser = *parsers_.back();
	CollectingErrorListener parseErr;
	parser.removeErrorListeners();
	parser.addErrorListener(&parseErr);
	auto *program = parser.program();
	if (!lexErr.errors.empty() || !parseErr.errors.empty()) {
		std::string msg = filename + ": " + (lexErr.errors.empty() ? parseErr.errors[0] : lexErr.errors[0]);
		throw SigilThrow{vstr(msg), ErrKind::Syntax, msg};
	}
	V programValue = vnull();
	try {
		if (hasMainEntry(program)) {
			/* 有 @main：脚本不再按顺序执行。
			 * 只跑声明（let/const/fun/class/enum/struct/when/include）把名字和触发器装好，
			 * 然后由 @main 作为入口驱动整个程序，程序值就是它的返回值（C++ main 的语义）。 */
			evalDeclarations(program);
			std::vector<V> argsList;
			for (auto &a : runArgs_) argsList.push_back(vstr(a));
			programValue = callTrigger("main", {vlist(argsList)});
		} else {
			programValue = eval(program);
		}
	} catch (const QuitSignal &) {
		quit_ = true;
		return vnull();
	}
	return programValue;
}

/** 剥掉 atomExpr / declAtom / controlAtom / dataAtom / atom 这些包装，
 *  拿到真正的语句节点（labeled 子类如 TriggerExprContext 命中即返回）。 */
static antlr4::tree::ParseTree *unwrapNode(antlr4::tree::ParseTree *n) {
	auto isStmt = [](antlr4::tree::ParseTree *x) {
		return dynamic_cast<SigilCore::TriggerExprContext *>(x) ||
		       dynamic_cast<SigilCore::LetExprContext *>(x) ||
		       dynamic_cast<SigilCore::ConstExprContext *>(x) ||
		       dynamic_cast<SigilCore::FuncExprContext *>(x) ||
		       dynamic_cast<SigilCore::ClassExprContext *>(x) ||
		       dynamic_cast<SigilCore::EnumExprContext *>(x) ||
		       dynamic_cast<SigilCore::StructExprContext *>(x);
	};
	while (n && !n->children.empty()) {
		if (isStmt(n)) return n;
		if (auto *a = dynamic_cast<SigilCore::AtomContext *>(n)) { n = a->children[0]; continue; }
		if (auto *ae = dynamic_cast<SigilCore::AtomExprContext *>(n)) { n = ae->children[0]; continue; }
		if (auto *da = dynamic_cast<SigilCore::DeclAtomContext *>(n)) { n = da->children[0]; continue; }
		if (auto *ca = dynamic_cast<SigilCore::ControlAtomContext *>(n)) { n = ca->children[0]; continue; }
		if (auto *dta = dynamic_cast<SigilCore::DataAtomContext *>(n)) { n = dta->children[0]; continue; }
		break;
	}
	return n;
}

static std::string triggerName(SigilCore::TriggerExprContext *tr) {
	std::string name;
	for (auto *tok : tr->triggerExpression()->exportName()->IDENTIFIER()) {
		if (!name.empty()) name += ".";
		name += tok->getText();
	}
	return name;
}

V Interp::runDeclarations(const std::string &source, const std::string &filename) {
	if (!filename.empty() && filename != "<source>") {
		const auto pos = filename.find_last_of('/');
		if (pos != std::string::npos) includeDirs.push_back(filename.substr(0, pos));
	}
	inputs_.push_back(std::make_unique<ANTLRInputStream>(source));
	auto &input = *inputs_.back();
	lexers_.push_back(std::make_unique<SigilLexer>(&input));
	auto &lexer = *lexers_.back();
	lexer.removeErrorListeners();
	streams_.push_back(std::make_unique<CommonTokenStream>(&lexer));
	auto &tokens = *streams_.back();
	parsers_.push_back(std::make_unique<SigilCore>(&tokens));
	auto &parser = *parsers_.back();
	parser.removeErrorListeners();
	auto *program = parser.program();
	evalDeclarations(program);
	return vnull();
}

bool Interp::hasMainEntry(SigilCore::ProgramContext *program) {
	auto isMainTrigger = [&](antlr4::tree::ParseTree *e) {
		auto *node = unwrapNode(e);
		if (auto *tr = dynamic_cast<SigilCore::TriggerExprContext *>(node))
			return triggerName(tr) == "main";
		return false;
	};
	for (auto *st : program->statement())
		if (isMainTrigger(st->expr())) return true;
	// 末尾不带分号的表达式也可能是 when @main { ... }
	if (program->expr() && isMainTrigger(program->expr())) return true;
	return false;
}

void Interp::evalDeclarations(SigilCore::ProgramContext *program) {
	auto evalIfDecl = [this](antlr4::tree::ParseTree *e) {
		auto *node = unwrapNode(e);
		const bool isDecl = dynamic_cast<SigilCore::LetExprContext *>(node) ||
		                    dynamic_cast<SigilCore::ConstExprContext *>(node) ||
		                    dynamic_cast<SigilCore::FuncExprContext *>(node) ||
		                    dynamic_cast<SigilCore::ClassExprContext *>(node) ||
		                    dynamic_cast<SigilCore::EnumExprContext *>(node) ||
		                    dynamic_cast<SigilCore::StructExprContext *>(node) ||
		                    dynamic_cast<SigilCore::TriggerExprContext *>(node);
		if (isDecl) eval(e);
	};
	for (auto *st : program->statement()) evalIfDecl(st->expr());
	if (program->expr()) evalIfDecl(program->expr()); // 末条无分号的声明
	return;
}

V Interp::callTrigger(const std::string &name, const std::vector<V> &args) {
	auto it = host_->triggers.find(name);
	if (it == host_->triggers.end()) return vnull();
	V last = vnull();
	for (auto &tr : it->second) last = invokeTrigger(tr, args);
	return last;
}

/* ───────────── 作用域工具 ───────────── */
/* 名字解析：先整体查，再按点分逐段取属性（用于 qq.Message 这类基类名） */
V Interp::lookupPath(const std::string &path) {
	{
		V hit;
		if (scope_->lookup(path, hit)) return hit;
	}
	auto pos = path.find('.');
	if (pos == std::string::npos) return lookup(path);
	V cur = lookup(path.substr(0, pos));
	size_t start = pos + 1;
	while (start <= path.size()) {
		auto next = path.find('.', start);
		const std::string part = path.substr(start, next == std::string::npos ? std::string::npos : next - start);
		V member = cur->getAttr(part);
		if (!member) throw SigilThrow{vnull(), ErrKind::Runtime, "没有成员 " + part};
		cur = member;
		if (next == std::string::npos) break;
		start = next + 1;
	}
	return cur;
}

/* ── 运行时类型校验 ── */
static std::string lowerName(const std::string &s) {
	std::string out = s;
	for (auto &c : out) c = (char)std::tolower((unsigned char)c);
	return out;
}

static bool isBuiltinType(const std::string &lower) {
	static const std::set<std::string> builtin = {
		"any", "int", "number", "float", "str", "string", "bool", "null",
		"list", "array", "dict", "map", "tuple", "fun", "function", "callable", "func",
		"object", "class", "void", "nil", "none",
	};
	return builtin.count(lower) > 0;
}

bool Interp::typeExists(const std::string &name) {
	if (isBuiltinType(lowerName(name))) return true;
	try {
		V v = lookupPath(name);
		return std::dynamic_pointer_cast<ClassV>(v) != nullptr;
	} catch (const SigilThrow &) {
		return false;
	}
}

static bool isInstanceOf(const std::shared_ptr<InstV> &inst, const std::shared_ptr<ClassV> &cls) {
	if (!inst || !cls) return false;
	std::vector<std::shared_ptr<ClassV>> stack{inst->cls};
	std::set<const ClassV *> seen;
	while (!stack.empty()) {
		auto cur = stack.back();
		stack.pop_back();
		if (!cur || seen.count(cur.get())) continue;
		seen.insert(cur.get());
		if (cur == cls) return true;
		for (auto &b : cur->bases) stack.push_back(b);
	}
	return false;
}

bool Interp::valueMatchesType(const std::string &typeNameRaw, const V &v) {
	const std::string typeName = isBuiltinType(lowerName(typeNameRaw)) ? lowerName(typeNameRaw) : typeNameRaw;
	if (typeName == "any" || typeName.empty()) return true;
	if (typeName == "void" || typeName == "nil" || typeName == "none")
		return std::dynamic_pointer_cast<NullV>(v) != nullptr;
	if (typeName == "int" || typeName == "number" || typeName == "float")
		return std::dynamic_pointer_cast<NumV>(v) != nullptr;
	if (typeName == "str" || typeName == "string") return std::dynamic_pointer_cast<StrV>(v) != nullptr;
	if (typeName == "bool") return std::dynamic_pointer_cast<BoolV>(v) != nullptr;
	if (typeName == "null") return std::dynamic_pointer_cast<NullV>(v) != nullptr;
	if (typeName == "list" || typeName == "array") {
		auto l = std::dynamic_pointer_cast<ListV>(v);
		return l && !l->isTuple;
	}
	if (typeName == "tuple") {
		auto l = std::dynamic_pointer_cast<ListV>(v);
		return l && l->isTuple;
	}
	if (typeName == "dict" || typeName == "map") return std::dynamic_pointer_cast<DictV>(v) != nullptr;
	if (typeName == "fun" || typeName == "function" || typeName == "callable" || typeName == "func")
		return std::dynamic_pointer_cast<FuncV>(v) != nullptr || std::dynamic_pointer_cast<NativeV>(v) != nullptr;
	if (typeName == "class") return std::dynamic_pointer_cast<ClassV>(v) != nullptr;
	// Object 是所有实例的根：除 Void 之外的值都算
	if (typeName == "object") return v && !std::dynamic_pointer_cast<NullV>(v);
	auto cls = std::dynamic_pointer_cast<ClassV>(lookupPath(typeName));
	if (!cls) return false;
	if (auto inst = std::dynamic_pointer_cast<InstV>(v)) return isInstanceOf(inst, cls);
	if (auto c = std::dynamic_pointer_cast<ClassV>(v)) return c == cls; // 允许传类本身
	return false;
}

void Interp::checkType(const std::string &typeName, const V &v, const std::string &what) {
	if (typeName.empty() || typeName == "any") return;
	if (!typeExists(typeName))
		throw SigilThrow{vnull(), ErrKind::Type, "未知类型 " + typeName + "（" + what + "）"};
	if (!valueMatchesType(typeName, v))
		throw SigilThrow{vnull(), ErrKind::Type,
		                 what + " 期望 " + typeName + "，得到 " + (v ? v->typeName() : std::string("null"))};
}

V Interp::lookup(const std::string &name) {
	V hit;
	if (scope_->lookup(name, hit)) return hit;
	V selfV;
	if (scope_->lookup("self", selfV)) {
		V v = selfV->getAttr(name);
		if (v) return v;
	}
	throw SigilThrow{vnull(), ErrKind::Runtime, "未定义的变量 " + name};
}

void Interp::bindParams(Scope &local, const ParamSpec &spec, const std::vector<V> &args,
                        const std::map<std::string, V> &named) {
	size_t pos = 0;
	auto bind = [&](const std::string &name, V value) {
		auto ty = spec.types.find(name);
		if (ty != spec.types.end()) checkType(ty->second, value, "参数 " + name);
		local.declare(name, value);
	};
	for (auto &name : spec.required) {
		auto it = named.find(name);
		if (it != named.end()) { bind(name, it->second); continue; }
		if (pos >= args.size()) throw SigilThrow{vnull(), ErrKind::Runtime, "缺少实参 " + name};
		bind(name, args[pos++]);
	}
	for (auto &[name, def] : spec.optional) {
		auto it = named.find(name);
		if (it != named.end()) { bind(name, it->second); continue; }
		if (pos < args.size()) bind(name, args[pos++]);
		else bind(name, def ? def : vnull());
	}
	if (!spec.rest.empty()) {
		std::vector<V> rest(args.begin() + std::min(pos, args.size()), args.end());
		local.declare(spec.rest, vlist(rest));
		pos = args.size();
	}
	if (!spec.namedRest.empty()) {
		V d = vdict();
		for (auto &[k, v] : named) d->setAttr(k, v);
		local.declare(spec.namedRest, d);
	}
}

V Interp::callFunc(const std::shared_ptr<FuncV> &fn, const std::vector<V> &args,
                   const std::map<std::string, V> &named, V self) {
	auto local = std::make_shared<Scope>(fn->closure ? fn->closure : scope_);
	ScopeP saved = scope_;
	scope_ = local;
	if (self) local->declare("self", self);
	try {
		bindParams(*local, fn->spec, args, named);
		V result = fn->impl(args, named, self);
		scope_ = saved;
		return result;
	} catch (...) {
		scope_ = saved;
		throw;
	}
}

V Interp::callValue(const V &callee, const std::vector<V> &args, const std::map<std::string, V> &named) {
	if (auto fn = std::dynamic_pointer_cast<FuncV>(callee)) return callFunc(fn, args, named, nullptr);
	if (auto nat = std::dynamic_pointer_cast<NativeV>(callee)) return nat->impl(args, named);
	if (auto cls = std::dynamic_pointer_cast<ClassV>(callee)) {
		auto inst = std::make_shared<InstV>(cls);
		V self = inst;
		inst->strHook = [this, self, cls]() -> V {
			V m = cls->lookup("$str$");
			if (!m) return nullptr;
			return callMethod(m, self, {});
		};
		V init = cls->lookup("$init$");
		if (init) {
			auto fn = std::dynamic_pointer_cast<FuncV>(init);
			if (fn) {
				// 构造：把实例作为 self 绑定
				auto local = std::make_shared<Scope>(fn->closure ? fn->closure : scope_);
				ScopeP saved = scope_;
				scope_ = local;
				local->declare("self", inst);
				std::vector<V> full = args;
				if (fn->spec.isMethod) full.insert(full.begin(), inst);
				bindParams(*local, fn->spec, full, named);
				fn->impl(args, named, inst);
				scope_ = saved;
			}
		}
		return inst;
	}
	throw SigilThrow{vnull(), ErrKind::Type, "该值不可调用"};
}

V Interp::callMethod(const V &fn, V self, const std::vector<V> &args, const std::map<std::string, V> &named) {
	auto f = std::dynamic_pointer_cast<FuncV>(fn);
	if (!f) return callValue(fn, args, named);
	/* 方法：第一个形参始终自动接收当前实例（调用方不传） */
	std::vector<V> full = args;
	if (f->spec.isMethod) full.insert(full.begin(), self);
	auto local = std::make_shared<Scope>(f->closure ? f->closure : scope_);
	ScopeP saved = scope_;
	scope_ = local;
	local->declare("self", self);
	bindParams(*local, f->spec, full, named);
	try {
		V r = f->impl(args, named, self);
		scope_ = saved;
		return r;
	} catch (...) {
		scope_ = saved;
		throw;
	}
}

V Host::call(const std::string &name, const std::vector<V> &args, const std::map<std::string, V> &named) {
	auto it = exports.find(name);
	if (it != exports.end()) return it->second(args, named);
	if (fallback) return fallback(name, args, named);
	throw SigilThrow{vnull(), ErrKind::Host, "宿主没有提供 @" + name};
}

/* ───────────── 程序 / 语句 / 块 ───────────── */
std::any Interp::visitProgram(SigilCore::ProgramContext *ctx) {
	for (auto *inc : ctx->includeStatement()) (void)inc;
	for (auto *st : ctx->statement()) eval(st);
	if (ctx->expr()) {
		return eval(ctx->expr());
	}
	return V(vnull());
}

std::any Interp::visitStatement(SigilCore::StatementContext *ctx) { return eval(ctx->expr()); }

V Interp::evalBlock(SigilCore::BlockContext *ctx, ScopeP outer) {
	auto local = std::make_shared<Scope>(outer);
	ScopeP saved = scope_;
	scope_ = local;
	V last = vnull();
	try {
		for (auto *st : ctx->statement()) last = eval(st);
		if (ctx->expr()) last = eval(ctx->expr());
		scope_ = saved;
		return last;
	} catch (...) {
		scope_ = saved;
		throw;
	}
}

std::any Interp::visitBlock(SigilCore::BlockContext *ctx) { return evalBlock(ctx, scope_); }

/* ───────────── 字面量 ───────────── */
std::any Interp::visitNumberExpr(SigilCore::NumberExprContext *ctx) {
	const std::string raw = ctx->getText();
	// 字面量可能带符号：-7 / +7
	bool neg = false;
	size_t sign = 0;
	if (!raw.empty() && (raw[0] == '-' || raw[0] == '+')) {
		neg = raw[0] == '-';
		sign = 1;
	}
	const std::string text = raw.substr(sign);
	// 无小数点/指数 → 任意精度整数；否则浮点
	if (text.find_first_of(".eE") == std::string::npos) {
		unsigned base = 10;
		size_t off = 0;
		if (text.size() > 2 && text[0] == '0') {
			const char c = text[1];
			if (c == 'x' || c == 'X') { base = 16; off = 2; }
			else if (c == 'b' || c == 'B') { base = 2; off = 2; }
			else if (c == 'o' || c == 'O') { base = 8; off = 2; }
		}
		BigInt v = 0;
		for (size_t i = off; i < text.size(); i++) {
			const char c = text[i];
			if (c == '_') continue;
			unsigned d = 0;
			if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
			else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a' + 10);
			else if (c >= 'A' && c <= 'F') d = (unsigned)(c - 'A' + 10);
			v *= base;
			v += d;
		}
		if (neg) v = -v;
		return V(vint(v));
	}
	double d = std::stod(text);
	return V(vnum(neg ? -d : d));
}
std::any Interp::visitStringExpr(SigilCore::StringExprContext *ctx) {
	const auto lit = parseStringLiteral(ctx->getText());
	if (lit.fmt) return V(evalFString(lit.body));
	return V(vstr(lit.body));
}

/* f-string：{expr} 求值后拼进结果，{{ }} 是字面花括号 */
V Interp::evalFString(const std::string &body) {
	std::string out;
	size_t i = 0;
	while (i < body.size()) {
		if (body[i] == '{' && i + 1 < body.size() && body[i + 1] == '{') { out += '{'; i += 2; continue; }
		if (body[i] == '}' && i + 1 < body.size() && body[i + 1] == '}') { out += '}'; i += 2; continue; }
		if (body[i] == '{') {
			size_t end = body.find('}', i + 1);
			if (end == std::string::npos) { out += body[i++]; continue; }
			const std::string src = body.substr(i + 1, end - i - 1);
			V v = evalInline(src);
			out += v->str();
			i = end + 1;
			continue;
		}
		out += body[i++];
	}
	return vstr(out);
}

/* 在当前位置把一小段源码当表达式求值（用于 f-string 插值）。
 * 解析树同样挂到解释器上，避免闭包捕获后悬垂。 */
V Interp::evalInline(const std::string &src) {
	inputs_.push_back(std::make_unique<antlr4::ANTLRInputStream>(src));
	auto &input = *inputs_.back();
	lexers_.push_back(std::make_unique<SigilLexer>(&input));
	auto &lexer = *lexers_.back();
	lexer.removeErrorListeners();
	streams_.push_back(std::make_unique<antlr4::CommonTokenStream>(&lexer));
	auto &tokens = *streams_.back();
	parsers_.push_back(std::make_unique<SigilCore>(&tokens));
	auto &parser = *parsers_.back();
	parser.removeErrorListeners();
	return eval(parser.program());
}
std::any Interp::visitBoolExpr(SigilCore::BoolExprContext *ctx) { return V(vbool(ctx->getText() == "true")); }
std::any Interp::visitNullExpr(SigilCore::NullExprContext *) { return V(vnull()); }

std::any Interp::visitIdentifierExpr(SigilCore::IdentifierExprContext *ctx) {
	return V(lookup(ctx->name()->getText()));
}

std::any Interp::visitListExpr(SigilCore::ListExprContext *ctx) {
	std::vector<V> items;
	for (auto *e : ctx->list()->expr()) items.push_back(eval(e));
	return V(vlist(items));
}
std::any Interp::visitTupleExpr(SigilCore::TupleExprContext *ctx) {
	std::vector<V> items;
	for (auto *e : ctx->tuple()->expr()) items.push_back(eval(e));
	return V(vtuple(items));
}
static V keyValue(Interp &it, SigilCore::PairContext *p);

std::any Interp::visitDictExpr(SigilCore::DictExprContext *ctx) {
	V d = vdict();
	for (auto *p : ctx->dict()->pair()) {
		auto exprs = p->expr();
		V key;
		try {
			key = eval(exprs[0]);
		} catch (const SigilThrow &) {
			key = vstr(exprs[0]->getText()); // ${a: 1} 里的裸名字当字符串键
		}
		std::dynamic_pointer_cast<DictV>(d)->set(key, eval(exprs[1]));
	}
	return V(d);
}
std::any Interp::visitPairExpr(SigilCore::PairExprContext *ctx) {
	auto exprs = ctx->pair()->expr();
	V key;
	try { key = eval(exprs[0]); } catch (const SigilThrow &) { key = vstr(exprs[0]->getText()); }
	V d = vdict();
	std::dynamic_pointer_cast<DictV>(d)->set(key, eval(exprs[1]));
	return V(d);
}
std::any Interp::visitParenExpr(SigilCore::ParenExprContext *ctx) { return V(eval(ctx->paren()->expr())); }
std::any Interp::visitBlockExpr(SigilCore::BlockExprContext *ctx) { return V(evalBlock(ctx->block(), scope_)); }

/* ───────────── 原子分派 ───────────── */
std::any Interp::visitAtom(SigilCore::AtomContext *ctx) { return eval(ctx->atomExpr()); }
std::any Interp::visitAtomExpr(SigilCore::AtomExprContext *ctx) { return eval(ctx->children[0]); }
std::any Interp::visitDeclAtom(SigilCore::DeclAtomContext *ctx) { return eval(ctx->children[0]); }
std::any Interp::visitControlAtom(SigilCore::ControlAtomContext *ctx) { return eval(ctx->children[0]); }
std::any Interp::visitDataAtom(SigilCore::DataAtomContext *ctx) { return eval(ctx->children[0]); }

} // namespace sigil

namespace sigil {

/* ───────────── 声明 ───────────── */
static std::vector<std::string> varNames(SigilCore::VarListContext *vl) {
	std::vector<std::string> out;
	for (auto *v : vl->var()) out.push_back(v->name()->getText());
	return out;
}

V Interp::declVars(SigilCore::LetExpressionContext *ctx, bool isConst) {
	auto names = varNames(ctx->varList());
	auto inits = ctx->expr();
	if (names.empty()) return vnull();
	if (names.size() > 1 && inits.size() == 1) {
		V v = eval(inits[0]);
		if (auto l = std::dynamic_pointer_cast<ListV>(v)) {
			if (l->items.size() != names.size())
				throw SigilThrow{vnull(), ErrKind::Runtime, "解构数量不匹配"};
			for (size_t i = 0; i < names.size(); i++) scope_->declare(names[i], l->items[i], isConst);
			return v;
		}
	}
	if (inits.empty()) {
		for (auto &n : names) scope_->declare(n, vnull(), isConst);
		return vnull();
	}
	if (inits.size() != names.size())
		throw SigilThrow{vnull(), ErrKind::Runtime, "声明数量与初值数量不一致"};
	V last = vnull();
	for (size_t i = 0; i < names.size(); i++) {
		last = eval(inits[i]);
		// let Vec = class (...) { } → 用变量名给匿名类命名（否则显示成 class）
		if (auto cls = std::dynamic_pointer_cast<ClassV>(last))
			if (cls->name == "class" || cls->name.empty()) cls->name = names[i];
		if (auto fn = std::dynamic_pointer_cast<FuncV>(last))
			if (fn->name.empty()) fn->name = names[i];
		scope_->declare(names[i], last, isConst);
	}
	return last;
}

std::any Interp::visitLetExpr(SigilCore::LetExprContext *ctx) { return V(declVars(ctx->letExpression(), false)); }
std::any Interp::visitConstExpr(SigilCore::ConstExprContext *ctx) {
	auto *c = ctx->constExpression();
	V last = vnull();
	auto names = varNames(c->varList());
	auto inits = c->expr();
	for (size_t i = 0; i < names.size(); i++) {
		last = i < inits.size() ? eval(inits[i]) : vnull();
		scope_->declare(names[i], last, true);
	}
	return V(last);
}

V Interp::makeFunction(SigilCore::FuncExpressionContext *ctx, bool isMethod) {
	ParamSpec spec;
	auto addType = [&](SigilCore::VarContext *v) {
		if (auto *tr = v->typeRef()) spec.types[v->name()->getText()] = tr->getText();
	};
	if (auto *args = ctx->argList()) {
		if (auto *reqs = args->argReqs())
			for (auto *rp : reqs->requiredParam()) {
				spec.required.push_back(rp->var()->name()->getText());
				addType(rp->var());
			}
		if (auto *opts = args->argOpts())
			for (auto *op : opts->optionalParam()) {
				spec.optional.push_back({op->var()->name()->getText(), eval(op->expr())});
				addType(op->var());
			}
		if (auto *rest = args->argRest()) {
			if (auto *star = rest->starParam()) spec.rest = star->var()->name()->getText();
			if (auto *nr = rest->namedRestParam()) spec.namedRest = nr->var()->name()->getText();
		}
	}
	spec.isMethod = isMethod;
	auto fv = std::dynamic_pointer_cast<FuncV>(vfunc(spec, "", isMethod, [body = ctx->block()](const std::vector<V> &, const std::map<std::string, V> &, V) -> V {
		// 在「当前正在执行的解释器」上求值函数体：
		// 函数可能在别的 interp（worker 线程）里被调用，this 捕获的是声明时的 mainInterp，
		// 会用错作用域（触发器局部变量在 worker，mainInterp 看不见 → "未定义的变量"）
		Interp* cur = current();
		try {
			return cur->evalBodyInCurrent(body);
		} catch (const ReturnSignal &r) {
			return r.value;
		}
	}));
	fv->closure = scope_;
	return fv;
}

V Interp::evalBodyInCurrent(SigilCore::BlockContext *ctx) {
	V last = vnull();
	for (auto *st : ctx->statement()) last = eval(st);
	if (ctx->expr()) last = eval(ctx->expr());
	return last;
}

std::any Interp::visitFuncExpr(SigilCore::FuncExprContext *ctx) { return V(makeFunction(ctx->funcExpression(), false)); }

std::any Interp::visitClassExpr(SigilCore::ClassExprContext *ctx) { return V(makeClass(ctx->classExpression())); }

V Interp::makeClass(SigilCore::ClassExpressionContext *ctx) {
	auto cls = std::make_shared<ClassV>();
	cls->name = "class";
	/* 新语法：class (基类1, 基类2, ...) —— 括号里是基类列表（typeRef，可点分） */
	for (auto *tr : ctx->typeRef()) {
		V base;
		try {
			base = lookupPath(tr->getText());
		} catch (const SigilThrow &) {
			throw SigilThrow{vnull(), ErrKind::Type, "基类 " + tr->getText() + " 未定义"};
		}
		auto b = std::dynamic_pointer_cast<ClassV>(base);
		if (!b) throw SigilThrow{vnull(), ErrKind::Type, "基类 " + tr->getText() + " 不是类"};
		cls->bases.push_back(b);
	}
	if (cls->bases.empty()) cls->bases.push_back(objectClass_);
	auto local = std::make_shared<Scope>(scope_);
	ScopeP saved = scope_;
	scope_ = local;
	try {
		auto *body = ctx->block();
		for (auto *st : body->statement()) {
			if (auto *e = st->expr()) {
				V v = eval(e);
				(void)v;
			}
		}
		for (auto &[name, binding] : local->vars) {
			V v = binding.first;
			if (auto fn = std::dynamic_pointer_cast<FuncV>(v)) { fn->isMethod = true; fn->spec.isMethod = true; }
			cls->fields[name] = v;
		}
		scope_ = saved;
	} catch (...) {
		scope_ = saved;
		throw;
	}
	return vclass(cls);
}

std::any Interp::visitEnumExpr(SigilCore::EnumExprContext *ctx) {
	auto cls = std::make_shared<ClassV>();
	cls->name = "enum";
	cls->bases.push_back(objectClass_);
	double next = 0;
	for (auto *item : ctx->enumExpression()->enumItem()) {
		const std::string name = item->IDENTIFIER()->getText();
		V v = item->expr() ? eval(item->expr()) : vnum(next);
		cls->fields[name] = v;
		next = (v->typeName() == "Number") ? std::static_pointer_cast<NumV>(v)->asDouble() + 1 : next + 1;
	}
	return V(vclass(cls));
}

std::any Interp::visitStructExpr(SigilCore::StructExprContext *ctx) {
	auto cls = std::make_shared<ClassV>();
	cls->name = "struct";
	cls->isStruct = true;
	cls->bases.push_back(objectClass_);
	for (auto *v : ctx->structExpression()->var()) {
		const std::string name = v->name()->getText();
		cls->structFields.push_back(name);
		cls->fields[name] = vnull();
	}
	return V(vclass(cls));
}

std::any Interp::visitStructInitExpr(SigilCore::StructInitExprContext *ctx) {
	auto *init = ctx->structInit();
	V target = lookup(init->IDENTIFIER()->getText());
	auto cls = std::dynamic_pointer_cast<ClassV>(target);
	if (!cls) throw SigilThrow{vnull(), ErrKind::Type, "结构体字面量需要结构体类型"};
	auto inst = std::make_shared<InstV>(cls);
	for (auto *f : init->structFieldInit()) inst->fields[f->IDENTIFIER()->getText()] = eval(f->expr());
	return V(inst);
}

/* ───────────── 控制流 ───────────── */
std::any Interp::visitIfElseExpr(SigilCore::IfElseExprContext *ctx) { return V(evalIf(ctx->ifelseExpression())); }

V Interp::evalIf(SigilCore::IfelseExpressionContext *ctx) {
	auto conds = ctx->expr();
	auto blocks = ctx->block();
	for (size_t i = 0; i < conds.size(); i++) {
		if (eval(conds[i])->truthy()) return evalBlock(blocks[i], scope_);
	}
	if (blocks.size() > conds.size()) return evalBlock(blocks.back(), scope_);
	return vnull();
}

std::any Interp::visitWhileExpr(SigilCore::WhileExprContext *ctx) { return V(evalWhile(ctx->whileExpression())); }

V Interp::evalWhile(SigilCore::WhileExpressionContext *ctx) {
	auto cond = ctx->expr();
	auto blocks = ctx->block();
	V last = vnull();
	bool broke = false;
	while (eval(cond)->truthy()) {
		try {
			last = evalBlock(blocks[0], scope_);
		} catch (const BreakSignal &) {
			broke = true;
			break;
		} catch (const ContinueSignal &) {
			continue;
		}
	}
	if (!broke && blocks.size() > 1) return evalBlock(blocks[1], scope_); // 没有 break 时才执行（Python 风格）
	return last;
}

std::any Interp::visitDoWhileExpr(SigilCore::DoWhileExprContext *ctx) {
	auto *d = ctx->dowhileExpression();
	auto blocks = d->block();
	V last = vnull();
	bool broke = false;
	do {
		try {
			last = evalBlock(blocks[0], scope_);
		} catch (const BreakSignal &) {
			broke = true;
			break;
		} catch (const ContinueSignal &) {
			continue;
		}
	} while (eval(d->expr())->truthy());
	if (!broke && blocks.size() > 1) return V(evalBlock(blocks[1], scope_));
	return V(last);
}

std::any Interp::visitForExpr(SigilCore::ForExprContext *ctx) {
	auto *f = ctx->forExpression();
	/* 按分号切分三段：children 里 expr 位置不连续，逐个扫描 */
	std::vector<SigilCore::ExprContext *> slots(3, nullptr);
	int slot = 0;
	for (auto *child : f->children) {
		if (child->getText() == ";") { slot++; continue; }
		if (auto *e = dynamic_cast<SigilCore::ExprContext *>(child)) {
			if (slot < 3) slots[slot] = e;
		}
	}
	auto loop = std::make_shared<Scope>(scope_);
	ScopeP saved = scope_;
	scope_ = loop;
	V last = vnull();
	bool broke = false;
	try {
		if (slots[0]) eval(slots[0]);
		while (!slots[1] || eval(slots[1])->truthy()) {
			try {
				last = evalBlock(f->block(0), scope_);
			} catch (const BreakSignal &) {
				broke = true;
				break;
			} catch (const ContinueSignal &) {
			}
			if (slots[2]) eval(slots[2]);
		}
		scope_ = saved;
	} catch (...) {
		scope_ = saved;
		throw;
	}
	if (!broke && f->block().size() > 1) return V(evalBlock(f->block(1), saved));
	return V(last);
}

std::any Interp::visitForeachExpr(SigilCore::ForeachExprContext *ctx) {
	auto *fe = ctx->foreachExpression();
	auto names = varNames(fe->varList());
	V iter = eval(fe->expr());
	auto list = std::dynamic_pointer_cast<ListV>(iter);
	if (!list) throw SigilThrow{vnull(), ErrKind::Type, "不可迭代"};
	V last = vnull();
	bool broke = false;
	for (auto &item : list->items) {
		auto loop = std::make_shared<Scope>(scope_);
		ScopeP saved = scope_;
		scope_ = loop;
		if (names.size() == 2) {
			if (auto pair = std::dynamic_pointer_cast<ListV>(item)) {
				if (pair->items.size() == 2) {
					loop->declare(names[0], pair->items[0]);
					loop->declare(names[1], pair->items[1]);
				}
			}
		} else loop->declare(names[0], item);
		try {
			last = evalBlock(fe->block(0), scope_);
			scope_ = saved;
		} catch (const BreakSignal &) {
			scope_ = saved;
			broke = true;
			break;
		} catch (const ContinueSignal &) {
			scope_ = saved;
			continue;
		}
	}
	if (!broke && fe->block().size() > 1) return V(evalBlock(fe->block(1), scope_));
	return V(last);
}

std::any Interp::visitReturnExpr(SigilCore::ReturnExprContext *ctx) {
	throw ReturnSignal{eval(ctx->returnExpression()->expr())};
}
std::any Interp::visitBreakExpr(SigilCore::BreakExprContext *) { throw BreakSignal{}; }
std::any Interp::visitContinueExpr(SigilCore::ContinueExprContext *) { throw ContinueSignal{}; }
std::any Interp::visitThrowExpr(SigilCore::ThrowExprContext *ctx) {
	V v = eval(ctx->throwExpression()->expr());
	throw SigilThrow{v, ErrKind::Runtime, v->str()};
}

std::any Interp::visitTryExpr(SigilCore::TryExprContext *ctx) { return V(evalTry(ctx->tryExpression())); }

V Interp::evalTry(SigilCore::TryExpressionContext *ctx) {
	auto blocks = ctx->block();
	try {
		V r = evalBlock(blocks[0], scope_);
		if (ctx->KEY_FINALLY() && blocks.size() > 1) (void)evalBlock(blocks.back(), scope_);
		return r;
	} catch (const SigilThrow &e) {
		if (ctx->KEY_CATCH().empty()) throw;
		V errv = vdict();
		errv->setAttr("message", vstr(e.message));
		errv->setAttr("kind", vstr(e.kind == ErrKind::Host ? "host" : e.kind == ErrKind::Type ? "type" : "runtime"));
		errv->setAttr("value", e.payload ? e.payload : vnull());
		auto cs = std::make_shared<Scope>(scope_);
		ScopeP saved = scope_;
		scope_ = cs;
		if (!ctx->IDENTIFIER().empty()) cs->declare(ctx->IDENTIFIER()[0]->getText(), errv);
		V r = evalBlock(blocks[1], scope_);
		scope_ = saved;
		if (ctx->KEY_FINALLY()) {
			auto fs = std::make_shared<Scope>(saved);
			scope_ = fs;
			evalBlock(blocks.back(), saved);
			scope_ = saved;
		}
		return r;
	}
}

std::any Interp::visitSwitchExpr(SigilCore::SwitchExprContext *ctx) { return V(evalSwitch(ctx->switchExpression())); }

V Interp::evalSwitch(SigilCore::SwitchExpressionContext *ctx) {
	V subject = eval(ctx->expr());
	for (auto *clause : ctx->switchClause()) {
		if (!clause->KEY_DEFAULT()) {
			if (!eval(clause->expr())->equals(subject)) continue;
		}
		V last = vnull();
		for (auto *st : clause->statement()) last = eval(st);
		return last;
	}
	return vnull();
}

} // namespace sigil

namespace sigil {

/* ───────────── 调用 / 成员 / 下标 ───────────── */
std::vector<V> Interp::evalArgs(SigilCore::CallArgsContext *ctx, std::map<std::string, V> *named) {
	std::vector<V> args;
	if (!ctx) return args;
	for (auto *item : ctx->argItem()) {
		if (auto *na = dynamic_cast<SigilCore::NamedArgItemContext *>(item)) {
			if (named) (*named)[na->IDENTIFIER()->getText()] = eval(na->expr());
		} else if (auto *na2 = dynamic_cast<SigilCore::NamedAssignArgItemContext *>(item)) {
			// 名字 = 值（等号写法），与冒号等价
			if (named) (*named)[na2->IDENTIFIER()->getText()] = eval(na2->expr());
		} else if (auto *pa = dynamic_cast<SigilCore::PosArgItemContext *>(item)) {
			args.push_back(eval(pa->expr()));
		}
	}
	return args;
}

std::any Interp::visitCallExpr(SigilCore::CallExprContext *ctx) {
	auto *call = ctx->callExpression();
	V callee = lookup(call->IDENTIFIER()->getText());
	std::map<std::string, V> named;
	auto args = evalArgs(call->callArgs(), &named);
	return V(callValue(callee, args, named));
}

std::any Interp::visitInvoke(SigilCore::InvokeContext *ctx) {
	V obj = eval(ctx->expr());
	const std::string name = ctx->name()->getText();
	V member = obj->getAttr(name);
	if (!member) throw SigilThrow{vnull(), ErrKind::Runtime, "<" + obj->typeName() + "> 没有成员 " + name};
	auto *argsCtx = ctx->callArgs();
	if (!argsCtx) return V(member);
	std::map<std::string, V> named;
	auto args = evalArgs(argsCtx, &named);
	if (auto fn = std::dynamic_pointer_cast<FuncV>(member)) {
		std::vector<V> full = args;
		if (fn->spec.isMethod) full.insert(full.begin(), obj);
		auto local = std::make_shared<Scope>(scope_);
		ScopeP saved = scope_;
		scope_ = local;
		local->declare("self", obj);
		bindParams(*local, fn->spec, full, named);
		V r = fn->impl(args, named, obj);
		scope_ = saved;
		return V(r);
	}
	return V(callValue(member, args, named));
}

std::any Interp::visitSelect(SigilCore::SelectContext *ctx) {
	V obj = eval(ctx->expr(0));
	if (auto *slice = ctx->slice()) {
		auto parts = slice->expr();
		V a = parts.size() > 0 ? eval(parts[0]) : nullptr;
		V b = parts.size() > 1 ? eval(parts[1]) : nullptr;
		V c = parts.size() > 2 ? eval(parts[2]) : nullptr;
		return V(opSlice(*this, obj, a, b, c));
	}
	return V(opIndex(*this, obj, eval(ctx->expr(1))));
}

/* ───────────── 运算符 ───────────── */
std::any Interp::visitPrefixOperation(SigilCore::PrefixOperationContext *ctx) {
	const std::string op = ctx->children[0]->getText();
	return V(opUnary(*this, op, eval(ctx->expr())));
}

std::any Interp::visitPostfixOperation(SigilCore::PostfixOperationContext *ctx) {
	V old = eval(ctx->expr());
	auto n = std::dynamic_pointer_cast<NumV>(old);
	if (!n) throw SigilThrow{vnull(), ErrKind::Type, "++/-- 只能用于数字"};
	const bool inc = ctx->children[1]->getText() == "++";
	V next;
	if (n->isInt) {
		BigInt iv = n->iv;
		if (inc) iv += 1; else iv -= 1;
		next = vint(iv);
	} else {
		next = vnum(inc ? n->dv + 1 : n->dv - 1);
	}
	assignTo(ctx->expr(), next);
	return V(old);
}

static std::string opText(tree::ParseTree *ctx) { return ctx->children[1]->getText(); }

std::any Interp::visitInfixPowOperation(SigilCore::InfixPowOperationContext *ctx) {
	return V(opBinary(*this, opText(ctx), eval(ctx->expr(0)), eval(ctx->expr(1))));
}
std::any Interp::visitInfixMulDivOperation(SigilCore::InfixMulDivOperationContext *ctx) {
	return V(opBinary(*this, opText(ctx), eval(ctx->expr(0)), eval(ctx->expr(1))));
}
std::any Interp::visitInfixAddSubOperation(SigilCore::InfixAddSubOperationContext *ctx) {
	return V(opBinary(*this, opText(ctx), eval(ctx->expr(0)), eval(ctx->expr(1))));
}
std::any Interp::visitBitShiftOperation(SigilCore::BitShiftOperationContext *ctx) {
	return V(opBinary(*this, opText(ctx), eval(ctx->expr(0)), eval(ctx->expr(1))));
}
std::any Interp::visitBitLogicOperation(SigilCore::BitLogicOperationContext *ctx) {
	return V(opBinary(*this, opText(ctx), eval(ctx->expr(0)), eval(ctx->expr(1))));
}
std::any Interp::visitLogicCompareOperation(SigilCore::LogicCompareOperationContext *ctx) {
	return V(opBinary(*this, opText(ctx), eval(ctx->expr(0)), eval(ctx->expr(1))));
}
std::any Interp::visitLogicEqualOperation(SigilCore::LogicEqualOperationContext *ctx) {
	return V(opBinary(*this, opText(ctx), eval(ctx->expr(0)), eval(ctx->expr(1))));
}
std::any Interp::visitInOperation(SigilCore::InOperationContext *ctx) {
	return V(opBinary(*this, "in", eval(ctx->expr(0)), eval(ctx->expr(1))));
}
std::any Interp::visitIsOperation(SigilCore::IsOperationContext *ctx) {
	V v = eval(ctx->expr());
	const std::string ty = ctx->typeRef()->getText();
	if (!typeExists(ty)) throw SigilThrow{vnull(), ErrKind::Type, "未知类型 " + ty};
	return V(vbool(valueMatchesType(ty, v)));
}

std::any Interp::visitLogicAndOperation(SigilCore::LogicAndOperationContext *ctx) {
	V left = eval(ctx->expr(0));
	if (!left->truthy()) return V(left);
	return V(eval(ctx->expr(1)));
}
std::any Interp::visitLogicOrOperation(SigilCore::LogicOrOperationContext *ctx) {
	V left = eval(ctx->expr(0));
	if (left->truthy()) return V(left);
	return V(eval(ctx->expr(1)));
}

/* ───────────── 赋值 ───────────── */
void Interp::assignTo(tree::ParseTree *target, V value) {
	if (auto *id = dynamic_cast<SigilCore::IdentifierExprContext *>(target)) {
		const std::string name = id->name()->getText();
		V tmp;
		bool isConst = false;
		if (scope_->lookup(name, tmp, &isConst)) {
			if (isConst || !scope_->assign(name, value))
				throw SigilThrow{vnull(), ErrKind::Runtime, "常量不可重新赋值"};
			return;
		}
		V selfV;
		if (scope_->lookup("self", selfV)) { selfV->setAttr(name, value); return; }
		throw SigilThrow{vnull(), ErrKind::Runtime, "未声明的变量 " + name};
	}
	if (auto *inv = dynamic_cast<SigilCore::InvokeContext *>(target)) {
		V obj = eval(inv->expr());
		obj->setAttr(inv->name()->getText(), value);
		return;
	}
	if (auto *sel = dynamic_cast<SigilCore::SelectContext *>(target)) {
		V obj = eval(sel->expr(0));
		opSetIndex(*this, obj, eval(sel->expr(1)), value);
		return;
	}
	if (auto *atom = dynamic_cast<SigilCore::AtomContext *>(target)) {
		assignTo(atom->atomExpr(), value);
		return;
	}
	if (auto *ae = dynamic_cast<SigilCore::AtomExprContext *>(target)) {
		assignTo(ae->children[0], value);
		return;
	}
	if (auto *da = dynamic_cast<SigilCore::DataAtomContext *>(target)) {
		assignTo(da->children[0], value);
		return;
	}
	throw SigilThrow{vnull(), ErrKind::Runtime, "该表达式不可赋值"};
}

std::any Interp::visitAssignOperation(SigilCore::AssignOperationContext *ctx) {
	auto *lv = ctx->lvalue();
	const std::string op = ctx->children[1]->getText();
	V rhs = eval(ctx->expr());
	auto names = lv->name();
	auto idxs = lv->expr();

	auto readLvalue = [&]() -> V {
		V v = lookup(names[0]->getText());
		for (size_t i = 1; i < names.size(); i++) v = v->getAttr(names[i]->getText());
		for (auto *idx : idxs) v = opIndex(*this, v, eval(idx));
		return v;
	};

	const bool compound = op != "=";
	const std::string baseOp = compound ? op.substr(0, op.size() - 1) : op;

	if (compound && names.size() == 1 && idxs.empty()) {
		// 简单名的复合赋值：整个「读-改-写」放进作用域锁里，避免多线程丢失更新
		const std::string name = names[0]->getText();
		V result = rhs;
		bool ok = scope_->update(name, [&](const V &cur) {
			result = opBinary(*this, baseOp, cur, rhs);
			return result;
		});
		if (ok) return V(result);
		V selfV;
		if (scope_->lookup("self", selfV)) {
			V cur2 = selfV->getAttr(name);
			V v = opBinary(*this, baseOp, cur2 ? cur2 : vnull(), rhs);
			selfV->setAttr(name, v);
			return V(v);
		}
		throw SigilThrow{vnull(), ErrKind::Runtime, "未声明的变量 " + name};
	}

	if (compound) {
		V cur = readLvalue();
		rhs = opBinary(*this, baseOp, cur, rhs);
	}

	if (names.size() == 1 && idxs.empty()) {
		const std::string name = names[0]->getText();
		V tmp;
		bool isConst = false;
		if (scope_->lookup(name, tmp, &isConst)) {
			if (isConst || !scope_->assign(name, rhs))
				throw SigilThrow{vnull(), ErrKind::Runtime, "常量不可重新赋值"};
		} else {
			V selfV;
			if (scope_->lookup("self", selfV)) selfV->setAttr(name, rhs);
			else throw SigilThrow{vnull(), ErrKind::Runtime, "未声明的变量 " + name};
		}
		return V(rhs);
	}
	V obj = lookup(names[0]->getText());
	for (size_t i = 1; i + 1 < names.size(); i++) obj = obj->getAttr(names[i]->getText());
	if (!idxs.empty()) opSetIndex(*this, obj, eval(idxs.back()), rhs);
	else obj->setAttr(names.back()->getText(), rhs);
	return V(rhs);
}

/* ───────────── 宿主接口 ───────────── */
std::any Interp::visitExportExpr(SigilCore::ExportExprContext *ctx) {
	auto *ex = ctx->exportExpression();
	std::string name;
	for (auto *t : ex->exportName()->IDENTIFIER()) {
		if (!name.empty()) name += ".";
		name += t->getText();
	}
	std::map<std::string, V> named;
	auto args = evalArgs(ex->callArgs(), &named);
	return V(host_->call(name, args, named));
}

std::any Interp::visitImportExpr(SigilCore::ImportExprContext *) { return V(vnull()); }

std::any Interp::visitTriggerExpr(SigilCore::TriggerExprContext *ctx) {
	auto *t = ctx->triggerExpression();
	std::string name;
	for (auto *tok : t->exportName()->IDENTIFIER()) {
		if (!name.empty()) name += ".";
		name += tok->getText();
	}
	Trigger tr;
	tr.body = t->block();
	tr.closure = scope_;
	if (auto *vl = t->varList())
		for (auto *v : vl->var()) tr.params.push_back(v->name()->getText());
	host_->triggers[name].push_back(tr);
	return V(vnull());
}

V Interp::triggerByName(const std::string &name, const std::vector<V> &args) {
	auto it = host_->triggers.find(name);
	if (it == host_->triggers.end()) return vnull();
	V last = vnull();
	for (auto &tr : it->second) last = invokeTrigger(tr, args);
	return last;
}

V Interp::invokeTrigger(const Trigger &tr, const std::vector<V> &args) {
	auto local = std::make_shared<Scope>(tr.closure);
	for (size_t i = 0; i < tr.params.size(); i++)
		local->declare(tr.params[i], i < args.size() ? args[i] : vnull());
	ScopeP saved = scope_;
	scope_ = local;
	try {
		V r = evalBlock(tr.body, local);
		scope_ = saved;
		return r;
	} catch (...) {
		scope_ = saved;
		throw;
	}
}

} // namespace sigil
