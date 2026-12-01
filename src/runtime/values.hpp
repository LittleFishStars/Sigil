// Sigil 值模型（C++17）：参考 Python —— 一切皆对象，类/实例/方法/魔法名
#pragma once
#include <stdio.h>
// boost 1.92 的 istream_peek 直接用全局 EOF，某些标准库组合下 <cstdio> 只给 std::EOF。
// 注意：生成的 ANTLR 头文件（SigilHeaderParser.h 等）里有 EOF() 方法，
// 它们必须在包含本头之前把宏解掉：#undef EOF，包含完再恢复（见 tokens.cpp / header.cpp）。
#ifndef EOF
#define EOF (-1)
#endif
// 提供一个宏开关，让包含生成头的 TU 可以临时关闭
#define SIGIL_EOF_DEFINED_HERE
#include <boost/multiprecision/cpp_int.hpp>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace sigil {

struct Value;
struct Scope;
using V = std::shared_ptr<Value>;

struct Value {
	virtual ~Value() = default;
	virtual std::string typeName() const = 0;
	virtual std::string str() const = 0;
	virtual std::string repr() const { return str(); }
	virtual bool truthy() const { return true; }
	virtual bool equals(const V &other) const { return this == other.get(); }
	virtual V getAttr(const std::string &) { return nullptr; }
	virtual void setAttr(const std::string &name, V) { throw std::runtime_error("字段 " + name + " 只读"); }
	virtual bool callable() const { return false; }
};

struct NullV : Value {
	static V make();
	std::string typeName() const override { return "Void"; }
	std::string str() const override { return "null"; }
	bool truthy() const override { return false; }
	bool equals(const V &o) const override { return dynamic_cast<NullV *>(o.get()) != nullptr; }
};

struct BoolV : Value {
	explicit BoolV(bool b) : value(b) {}
	bool value;
	std::string typeName() const override { return "Bool"; }
	std::string str() const override { return value ? "true" : "false"; }
	bool truthy() const override { return value; }
	bool equals(const V &o) const override;
};

using BigInt = boost::multiprecision::cpp_int;

/** Number：整数用 BigInt（任意精度，等同 Python int），小数用 double */
struct NumV : Value {
	bool isInt = false;
	BigInt iv = 0;
	double dv = 0;

	explicit NumV(double n) : isInt(false), dv(n) {}
	explicit NumV(const BigInt &n) : isInt(true), iv(n) {}
	explicit NumV(long long n) : isInt(true), iv(n) {}

	double asDouble() const { return isInt ? iv.convert_to<double>() : dv; }
	long long asLong() const { return isInt ? static_cast<long long>(iv) : (long long)dv; }

	std::string typeName() const override { return "Number"; }
	std::string str() const override;
	bool truthy() const override { return isInt ? iv != 0 : dv != 0; }
	bool equals(const V &o) const override;
};

struct StrV : Value {
	explicit StrV(std::string s) : value(std::move(s)) {}
	std::string value;
	std::string typeName() const override { return "String"; }
	std::string str() const override { return value; }
	std::string repr() const override;
	bool truthy() const override { return !value.empty(); }
	bool equals(const V &o) const override;
};

struct ListV : Value {
	std::vector<V> items;
	bool isTuple = false; // $() 字面量 → Tuple，$[] → List
	std::string typeName() const override { return isTuple ? "Tuple" : "List"; }
	std::string str() const override;
	bool truthy() const override { return !items.empty(); }
	bool equals(const V &o) const override;
};

struct DictV : Value {
	std::vector<std::pair<V, V>> entries;
	V get(const V &key) const;
	void set(const V &key, V value);
	std::string typeName() const override { return "Dict"; }
	std::string str() const override;
	bool truthy() const override { return !entries.empty(); }
	V getAttr(const std::string &name) override;
	void setAttr(const std::string &name, V v) override;
};

struct ClassV;
struct InstV;

// 形参：必需 / 带默认值 / *rest / **named
struct ParamSpec {
	std::vector<std::string> required;
	std::vector<std::pair<std::string, V>> optional;
	std::string rest;
	std::string namedRest;
	std::map<std::string, std::string> types; // 形参名 -> 类型注解（运行时校验）
	bool isMethod = false;                    // 方法：第一个形参自动接收 self
};

struct FuncV : Value {
	ParamSpec spec;
	std::string name;
	bool isMethod = false;
	std::shared_ptr<Scope> closure; // 声明处作用域
	std::function<V(const std::vector<V> &, const std::map<std::string, V> &, V self)> impl;
	std::string typeName() const override { return "Func"; }
	std::string str() const override { return "<fun " + (name.empty() ? std::string("匿名") : name) + ">"; }
	bool callable() const override { return true; }
};

struct NativeV : Value {
	std::string name;
	std::function<V(const std::vector<V> &, const std::map<std::string, V> &)> impl;
	std::string typeName() const override { return "Func"; }
	std::string str() const override { return "<native " + name + ">"; }
	bool callable() const override { return true; }
};

struct ClassV : Value {
	std::string name;
	std::vector<std::shared_ptr<ClassV>> bases;
	std::map<std::string, V> fields;
	bool isStruct = false;
	std::vector<std::string> structFields;
	V lookup(const std::string &n) const;
	bool extends(const std::shared_ptr<ClassV> &base) const;
	std::string typeName() const override { return "Class"; }
	std::string str() const override { return "<class " + name + ">"; }
	V getAttr(const std::string &n) override { return lookup(n); }
	void setAttr(const std::string &n, V v) override { fields[n] = v; }
	bool callable() const override { return true; }
};

struct InstV : Value {
	std::shared_ptr<ClassV> cls;
	std::map<std::string, V> fields;
	std::function<V()> strHook; // 由解释器注入：调用 $str$
	explicit InstV(std::shared_ptr<ClassV> c) : cls(std::move(c)) {}
	std::string typeName() const override { return cls->name; }
	std::string str() const override;
	V getAttr(const std::string &n) override;
	void setAttr(const std::string &n, V v) override { fields[n] = v; }
};

// 构造助手
V vnull();
V vbool(bool b);
V vnum(double n);
V vint(long long n);
V vint(const BigInt &n);
V vstr(std::string s);
V vlist(std::vector<V> items = {});
V vtuple(std::vector<V> items = {});
V vdict();
V vfunc(ParamSpec spec, std::string name, bool isMethod,
        std::function<V(const std::vector<V> &, const std::map<std::string, V> &, V)> impl);
V vnative(std::string name, std::function<V(const std::vector<V> &, const std::map<std::string, V> &)> impl);
V vclass(std::shared_ptr<ClassV> c);
V vinst(std::shared_ptr<ClassV> c);

std::string joinRepr(const std::vector<V> &items);

} // namespace sigil
