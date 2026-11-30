#include "values.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <stdexcept>

namespace sigil {

V NullV::make() { static V singleton = std::make_shared<NullV>(); return singleton; }

bool BoolV::equals(const V &o) const {
	auto b = std::dynamic_pointer_cast<BoolV>(o);
	return b && b->value == value;
}

std::string NumV::str() const {
	if (isInt) return iv.convert_to<std::string>();
	if (std::floor(dv) == dv && std::isfinite(dv)) {
		std::ostringstream os;
		os << (long long)dv;
		return os.str();
	}
	std::ostringstream os;
	os << dv;
	return os.str();
}

bool NumV::equals(const V &o) const {
	auto n = std::dynamic_pointer_cast<NumV>(o);
	if (!n) return false;
	if (isInt && n->isInt) return iv == n->iv;
	if (!isInt && !n->isInt) return dv == n->dv;
	return asDouble() == n->asDouble();
}

std::string StrV::repr() const {
	std::string out = "\"";
	for (char c : value) {
		if (c == '"' || c == '\\') { out += '\\'; out += c; }
		else if (c == '\n') out += "\\n";
		else if (c == '\t') out += "\\t";
		else out += c;
	}
	return out + "\"";
}

bool StrV::equals(const V &o) const {
	auto s = std::dynamic_pointer_cast<StrV>(o);
	return s && s->value == value;
}

std::string joinRepr(const std::vector<V> &items) {
	std::string out;
	for (size_t i = 0; i < items.size(); i++) {
		if (i) out += ", ";
		out += items[i]->repr();
	}
	return out;
}

std::string ListV::str() const {
	const std::string inner = joinRepr(items);
	return isTuple ? "(" + inner + ")" : "[" + inner + "]";
}

bool ListV::equals(const V &o) const {
	auto l = std::dynamic_pointer_cast<ListV>(o);
	if (!l || l->items.size() != items.size()) return false;
	for (size_t i = 0; i < items.size(); i++)
		if (!items[i]->equals(l->items[i])) return false;
	return true;
}

static std::string keyOf(const V &k) {
	if (auto s = std::dynamic_pointer_cast<StrV>(k)) return "s:" + s->value;
	if (auto n = std::dynamic_pointer_cast<NumV>(k)) return "n:" + n->str();
	if (auto b = std::dynamic_pointer_cast<BoolV>(k)) return "b:" + std::string(b->value ? "1" : "0");
	return "o:" + k->repr();
}

V DictV::get(const V &key) const {
	const std::string k = keyOf(key);
	for (auto &e : entries)
		if (keyOf(e.first) == k) return e.second;
	return nullptr;
}

void DictV::set(const V &key, V value) {
	const std::string k = keyOf(key);
	for (auto &e : entries)
		if (keyOf(e.first) == k) { e.second = value; return; }
	entries.emplace_back(key, value);
}

std::string DictV::str() const {
	std::string out = "{";
	for (size_t i = 0; i < entries.size(); i++) {
		if (i) out += ", ";
		out += entries[i].first->repr() + ": " + entries[i].second->repr();
	}
	return out + "}";
}

V DictV::getAttr(const std::string &name) { return get(vstr(name)); }
void DictV::setAttr(const std::string &name, V v) { set(vstr(name), v); }

V ClassV::lookup(const std::string &n) const {
	auto it = fields.find(n);
	if (it != fields.end()) return it->second;
	for (auto &b : bases) {
		V found = b->lookup(n);
		if (found) return found;
	}
	return nullptr;
}

bool ClassV::extends(const std::shared_ptr<ClassV> &base) const {
	if (this == base.get()) return true;
	for (auto &b : bases)
		if (b->extends(base)) return true;
	return false;
}

V InstV::getAttr(const std::string &n) {
	auto it = fields.find(n);
	if (it != fields.end()) return it->second;
	return cls->lookup(n);
}

std::string InstV::str() const {
	if (strHook) {
		V r = strHook();
		if (r) return r->str();
	}
	return "<" + cls->name + " 实例>";
}

V vnull() { return NullV::make(); }
V vbool(bool b) { return std::make_shared<BoolV>(b); }
V vnum(double n) { return std::make_shared<NumV>(n); }
V vint(long long n) { return std::make_shared<NumV>(n); }
V vint(const BigInt &n) { return std::make_shared<NumV>(n); }
V vstr(std::string s) { return std::make_shared<StrV>(std::move(s)); }
V vlist(std::vector<V> items) {
	auto v = std::make_shared<ListV>();
	v->items = std::move(items);
	return v;
}

V vtuple(std::vector<V> items) {
	auto v = std::make_shared<ListV>();
	v->items = std::move(items);
	v->isTuple = true;
	return v;
}
V vdict() { return std::make_shared<DictV>(); }
V vfunc(ParamSpec spec, std::string name, bool isMethod,
        std::function<V(const std::vector<V> &, const std::map<std::string, V> &, V)> impl) {
	auto f = std::make_shared<FuncV>();
	f->spec = std::move(spec);
	f->name = std::move(name);
	f->isMethod = isMethod;
	f->impl = std::move(impl);
	return f;
}
V vnative(std::string name, std::function<V(const std::vector<V> &, const std::map<std::string, V> &)> impl) {
	auto n = std::make_shared<NativeV>();
	n->name = std::move(name);
	n->impl = std::move(impl);
	return n;
}
V vclass(std::shared_ptr<ClassV> c) { return c; }
V vinst(std::shared_ptr<ClassV> c) { return std::make_shared<InstV>(std::move(c)); }

} // namespace sigil
