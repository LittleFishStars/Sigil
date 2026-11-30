// Sigil 解释器（C++17）：Visitor 遍历 ANTLR 语法树，作用域显式传递
#pragma once
#include "SigilCore.h"
#include "SigilLexer.h"
#include "SigilCoreBaseVisitor.h"
#include "values.hpp"
#include <functional>
#include <map>
#include <memory>
#include <string>

namespace sigil {

enum class ErrKind { Syntax, Runtime, Type, Host };

struct SigilThrow {
	V payload;
	ErrKind kind = ErrKind::Runtime;
	std::string message;
};

struct BreakSignal { std::string label; };
struct ContinueSignal { std::string label; };
struct ReturnSignal { V value; };
/** @quit()：不是错误，直接结束当前 run */
struct QuitSignal {};

struct Scope;
using ScopeP = std::shared_ptr<Scope>;

/** 作用域用 shared_ptr 连成链：闭包需要比创建它的块活得更久 */
struct Scope {
	ScopeP parent;
	std::map<std::string, std::pair<V, bool>> vars; // name -> (value, is_const)
	explicit Scope(ScopeP p = nullptr) : parent(std::move(p)) {}
	void declare(const std::string &name, V v, bool isConst = false) { vars[name] = {v, isConst}; }
	std::pair<V, bool> *find(const std::string &name) {
		for (Scope *s = this; s; s = s->parent.get()) {
			auto it = s->vars.find(name);
			if (it != s->vars.end()) return &it->second;
		}
		return nullptr;
	}
};

using HostFn = std::function<V(const std::vector<V> &, const std::map<std::string, V> &)>;

struct Host {
	std::map<std::string, HostFn> exports;
	/** 未注册的 @导出 交给它处理（跨进程桥用）；为空则抛 ErrKind::Host */
	std::function<V(const std::string &, const std::vector<V> &, const std::map<std::string, V> &)> fallback;
	std::map<std::string,
	         std::vector<std::pair<std::vector<std::string>, std::function<V(const std::vector<V> &)>>>> triggers;
	void reg(const std::string &name, HostFn fn) { exports[name] = std::move(fn); }
	V call(const std::string &name, const std::vector<V> &args, const std::map<std::string, V> &named);
};

class Interp : public SigilCoreBaseVisitor {
public:
	explicit Interp(std::shared_ptr<Host> host);
	V run(const std::string &source, const std::string &filename = "<source>",
	      const std::vector<std::string> &args = {});
	/** 上一次 run 传入的运行参数 */
	const std::vector<std::string> &runArgs() const { return runArgs_; }
	/** 每次宿主事件处理前重置步数配额（否则前一个事件会耗尽后续事件的预算） */
	void resetSteps() { steps_ = 0; }
	/** 是否因为 @quit() 提前结束 */
	bool quit() const { return quit_; }

	/* 调用入口（函数 / 原生 / 类） */
	V callValue(const V &callee, const std::vector<V> &args, const std::map<std::string, V> &named);
	/** 带接收者调用（方法 / 魔法名） */
	V callMethod(const V &fn, V self, const std::vector<V> &args, const std::map<std::string, V> &named = {});

	std::any visitProgram(SigilCore::ProgramContext *ctx) override;
	std::any visitStatement(SigilCore::StatementContext *ctx) override;
	std::any visitBlock(SigilCore::BlockContext *ctx) override;

	/* 表达式：labeled 备选 */
	std::any visitLetExpr(SigilCore::LetExprContext *ctx) override;
	std::any visitConstExpr(SigilCore::ConstExprContext *ctx) override;
	std::any visitFuncExpr(SigilCore::FuncExprContext *ctx) override;
	std::any visitClassExpr(SigilCore::ClassExprContext *ctx) override;
	std::any visitEnumExpr(SigilCore::EnumExprContext *ctx) override;
	std::any visitStructExpr(SigilCore::StructExprContext *ctx) override;
	std::any visitStructInitExpr(SigilCore::StructInitExprContext *ctx) override;
	std::any visitIfElseExpr(SigilCore::IfElseExprContext *ctx) override;
	std::any visitWhileExpr(SigilCore::WhileExprContext *ctx) override;
	std::any visitDoWhileExpr(SigilCore::DoWhileExprContext *ctx) override;
	std::any visitForExpr(SigilCore::ForExprContext *ctx) override;
	std::any visitForeachExpr(SigilCore::ForeachExprContext *ctx) override;
	std::any visitReturnExpr(SigilCore::ReturnExprContext *ctx) override;
	std::any visitBreakExpr(SigilCore::BreakExprContext *ctx) override;
	std::any visitContinueExpr(SigilCore::ContinueExprContext *ctx) override;
	std::any visitThrowExpr(SigilCore::ThrowExprContext *ctx) override;
	std::any visitTryExpr(SigilCore::TryExprContext *ctx) override;
	std::any visitSwitchExpr(SigilCore::SwitchExprContext *ctx) override;
	std::any visitExportExpr(SigilCore::ExportExprContext *ctx) override;
	std::any visitImportExpr(SigilCore::ImportExprContext *ctx) override;
	std::any visitTriggerExpr(SigilCore::TriggerExprContext *ctx) override;
	std::any visitIdentifierExpr(SigilCore::IdentifierExprContext *ctx) override;
	std::any visitNumberExpr(SigilCore::NumberExprContext *ctx) override;
	std::any visitStringExpr(SigilCore::StringExprContext *ctx) override;
	std::any visitBoolExpr(SigilCore::BoolExprContext *ctx) override;
	std::any visitNullExpr(SigilCore::NullExprContext *ctx) override;
	std::any visitListExpr(SigilCore::ListExprContext *ctx) override;
	std::any visitTupleExpr(SigilCore::TupleExprContext *ctx) override;
	std::any visitDictExpr(SigilCore::DictExprContext *ctx) override;
	std::any visitPairExpr(SigilCore::PairExprContext *ctx) override;
	std::any visitParenExpr(SigilCore::ParenExprContext *ctx) override;
	std::any visitBlockExpr(SigilCore::BlockExprContext *ctx) override;
	std::any visitCallExpr(SigilCore::CallExprContext *ctx) override;
	std::any visitInvoke(SigilCore::InvokeContext *ctx) override;
	std::any visitSelect(SigilCore::SelectContext *ctx) override;
	std::any visitPrefixOperation(SigilCore::PrefixOperationContext *ctx) override;
	std::any visitPostfixOperation(SigilCore::PostfixOperationContext *ctx) override;
	std::any visitInfixPowOperation(SigilCore::InfixPowOperationContext *ctx) override;
	std::any visitInfixMulDivOperation(SigilCore::InfixMulDivOperationContext *ctx) override;
	std::any visitInfixAddSubOperation(SigilCore::InfixAddSubOperationContext *ctx) override;
	std::any visitBitShiftOperation(SigilCore::BitShiftOperationContext *ctx) override;
	std::any visitBitLogicOperation(SigilCore::BitLogicOperationContext *ctx) override;
	std::any visitLogicCompareOperation(SigilCore::LogicCompareOperationContext *ctx) override;
	std::any visitLogicEqualOperation(SigilCore::LogicEqualOperationContext *ctx) override;
	std::any visitInOperation(SigilCore::InOperationContext *ctx) override;
	std::any visitIsOperation(SigilCore::IsOperationContext *ctx) override;
	std::any visitLogicAndOperation(SigilCore::LogicAndOperationContext *ctx) override;
	std::any visitLogicOrOperation(SigilCore::LogicOrOperationContext *ctx) override;
	std::any visitAssignOperation(SigilCore::AssignOperationContext *ctx) override;
	std::any visitAtom(SigilCore::AtomContext *ctx) override;
	std::any visitAtomExpr(SigilCore::AtomExprContext *ctx) override;
	std::any visitDeclAtom(SigilCore::DeclAtomContext *ctx);
	std::any visitControlAtom(SigilCore::ControlAtomContext *ctx);
	std::any visitDataAtom(SigilCore::DataAtomContext *ctx);

private:
	V eval(antlr4::tree::ParseTree *tree);
	V evalBlock(SigilCore::BlockContext *ctx, ScopeP outer);
	/** 在当前作用域里执行块内容（不新建作用域，用于函数体） */
	V evalBodyInCurrent(SigilCore::BlockContext *ctx);
	/** f-string 插值求值 */
	V evalFString(const std::string &body);
	V evalInline(const std::string &src);
	void installObjectBase();
	void installBuiltins();
	/** 顶层是否声明了 when @main(...) */
	bool hasMainEntry(SigilCore::ProgramContext *program);
	/** 只执行“声明类”顶层语句（let/const/fun/class/enum/struct/when/include） */
	void evalDeclarations(SigilCore::ProgramContext *program);
	V callTrigger(const std::string &name, const std::vector<V> &args);
	V evalIf(SigilCore::IfelseExpressionContext *ctx);
	V evalWhile(SigilCore::WhileExpressionContext *ctx);
	V evalDoWhile(SigilCore::DowhileExpressionContext *ctx);
	V evalFor(SigilCore::ForExpressionContext *ctx);
	V evalForeach(SigilCore::ForeachExpressionContext *ctx);
	V evalTry(SigilCore::TryExpressionContext *ctx);
	V evalSwitch(SigilCore::SwitchExpressionContext *ctx);
	V evalExport(SigilCore::ExportExpressionContext *ctx);
	V evalTrigger(SigilCore::TriggerExpressionContext *ctx);
	V declVars(SigilCore::LetExpressionContext *ctx, bool isConst);
	V declVarsConst(SigilCore::ConstExpressionContext *ctx);
	V makeFunction(SigilCore::FuncExpressionContext *ctx, bool isMethod);
	V makeClass(SigilCore::ClassExpressionContext *ctx);
	V callFunc(const std::shared_ptr<FuncV> &fn, const std::vector<V> &args,
	           const std::map<std::string, V> &named, V self);
	V lookup(const std::string &name);
	/* 运行时类型校验 */
	bool typeExists(const std::string &name);
	bool valueMatchesType(const std::string &typeName, const V &v);
	void checkType(const std::string &typeName, const V &v, const std::string &what);
	V lookupPath(const std::string &path);
	void assignTo(antlr4::tree::ParseTree *target, V value);
	void bindParams(Scope &local, const ParamSpec &spec, const std::vector<V> &args,
	                const std::map<std::string, V> &named);

	std::vector<V> evalArgs(SigilCore::CallArgsContext *ctx, std::map<std::string, V> *named);

	std::shared_ptr<Host> host_;
	ScopeP scope_;
	ScopeP globals_;
	std::shared_ptr<ClassV> objectClass_;
	std::vector<std::string> runArgs_;
	bool quit_ = false;
	/* 语法树必须比解释过程活得久：闭包/方法体里保存着 ctx 指针，
	 * 所以 lexer/token/parser 全部挂在解释器上（每次 run 追加一份）。 */
	std::vector<std::unique_ptr<antlr4::ANTLRInputStream>> inputs_;
	std::vector<std::unique_ptr<SigilLexer>> lexers_;
	std::vector<std::unique_ptr<antlr4::CommonTokenStream>> streams_;
	std::vector<std::unique_ptr<SigilCore>> parsers_;
	long steps_ = 0;
	long maxSteps_ = 5000000;
};

/* 运算符与内建（ops.cpp） */
V opBinary(Interp &it, const std::string &op, V a, V b);
V opUnary(Interp &it, const std::string &op, V a);
V opIndex(Interp &it, V obj, V idx);
V opSlice(Interp &it, V obj, V start, V stop, V step);
void opSetIndex(Interp &it, V obj, V idx, V val);
V opLen(V v);
std::string opToString(const V &v);

} // namespace sigil
