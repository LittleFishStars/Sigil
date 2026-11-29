#include "interp.hpp"
#include <algorithm>
#include <cmath>

namespace sigil {

static V callMagic(Interp &it, V recv, const std::string &name, const std::vector<V> &args) {
	V m = recv->getAttr(name);
	if (!m) return nullptr;
	if (!std::dynamic_pointer_cast<FuncV>(m)) return nullptr;
	return it.callMethod(m, recv, args);
}

static double asNum(V v) {
	auto n = std::dynamic_pointer_cast<NumV>(v);
	if (!n) throw SigilThrow{vnull(), ErrKind::Type, "需要数字，得到 " + v->typeName()};
	return n->value;
}
static bool isNum(V v) { return std::dynamic_pointer_cast<NumV>(v) != nullptr; }
static bool isStr(V v) { return std::dynamic_pointer_cast<StrV>(v) != nullptr; }
static std::string asStr(V v) { return std::static_pointer_cast<StrV>(v)->value; }

V opBinary(Interp &it, const std::string &op, V a, V b) {
	// 先查魔法名
	static const std::map<std::string, std::string> magic = {
		{"+", "$add$"}, {"-", "$sub$"}, {"*", "$mul$"}, {"/", "$div$"}, {"//", "$idiv$"},
		{"%", "$mod$"}, {"**", "$pow$"}, {"<", "$lt$"}, {"<=", "$le$"}, {">", "$gt$"},
		{">=", "$ge$"}, {"==", "$eq$"}, {"!=", "$ne$"}, {"in", "$contains$"},
	};
	auto mit = magic.find(op);
	if (mit != magic.end()) {
		V recv = op == "in" ? b : a;
		V r = callMagic(it, recv, mit->second, {op == "in" ? a : b});
		if (r) return r;
	}

	if (op == "+") {
		if (isStr(a) || isStr(b)) return vstr(a->str() + b->str()); // 任一字符串 → 拼接
		if (auto la = std::dynamic_pointer_cast<ListV>(a)) {
			if (auto lb = std::dynamic_pointer_cast<ListV>(b)) {
				std::vector<V> items = la->items;
				items.insert(items.end(), lb->items.begin(), lb->items.end());
				return vlist(items);
			}
		}
		return vnum(asNum(a) + asNum(b));
	}
	if (op == "-") return vnum(asNum(a) - asNum(b));
	if (op == "*") {
		if (isStr(a) && isNum(b)) {
			std::string s;
			for (int i = 0; i < (int)asNum(b); i++) s += asStr(a);
			return vstr(s);
		}
		return vnum(asNum(a) * asNum(b));
	}
	if (op == "/") {
		if (asNum(b) == 0) throw SigilThrow{vnull(), ErrKind::Runtime, "除以零"};
		return vnum(asNum(a) / asNum(b));
	}
	if (op == "//") {
		if (asNum(b) == 0) throw SigilThrow{vnull(), ErrKind::Runtime, "除以零"};
		return vnum(std::floor(asNum(a) / asNum(b)));
	}
	if (op == "%") {
		if (asNum(b) == 0) throw SigilThrow{vnull(), ErrKind::Runtime, "取模零"};
		double r = std::fmod(asNum(a), asNum(b));
		if (r < 0) r += std::fabs(asNum(b));
		return vnum(r);
	}
	if (op == "%%") return vnum(std::fmod(asNum(a), asNum(b)));
	if (op == "**") return vnum(std::pow(asNum(a), asNum(b)));
	if (op == "&") return vnum((long long)asNum(a) & (long long)asNum(b));
	if (op == "|") return vnum((long long)asNum(a) | (long long)asNum(b));
	if (op == "^") return vnum((long long)asNum(a) ^ (long long)asNum(b));
	if (op == "<<") return vnum((long long)asNum(a) << (long long)asNum(b));
	if (op == ">>") return vnum((long long)asNum(a) >> (long long)asNum(b));
	if (op == ">>>") return vnum((unsigned long long)asNum(a) >> (unsigned long long)asNum(b));
	if (op == "==") return vbool(a->equals(b));
	if (op == "===") return vbool(a == b);
	if (op == "!=") return vbool(!a->equals(b));
	if (op == "<" || op == "<=" || op == ">" || op == ">=") {
		int cmp = 0;
		if (isNum(a) && isNum(b)) cmp = asNum(a) < asNum(b) ? -1 : (asNum(a) > asNum(b) ? 1 : 0);
		else if (isStr(a) && isStr(b)) cmp = asStr(a).compare(asStr(b));
		else throw SigilThrow{vnull(), ErrKind::Type, "不可比较"};
		if (op == "<") return vbool(cmp < 0);
		if (op == "<=") return vbool(cmp <= 0);
		if (op == ">") return vbool(cmp > 0);
		return vbool(cmp >= 0);
	}
	if (op == "in") {
		if (auto d = std::dynamic_pointer_cast<DictV>(b)) return vbool(d->get(a) != nullptr);
		if (auto l = std::dynamic_pointer_cast<ListV>(b)) {
			for (auto &x : l->items) if (x->equals(a)) return vbool(true);
			return vbool(false);
		}
		if (isStr(a) && isStr(b)) return vbool(asStr(b).find(asStr(a)) != std::string::npos);
		throw SigilThrow{vnull(), ErrKind::Type, "in 的右侧不可包含"};
	}
	if (op == "&&") return vbool(a->truthy() && b->truthy());
	if (op == "||") return vbool(a->truthy() || b->truthy());
	throw SigilThrow{vnull(), ErrKind::Runtime, "未知运算符 " + op};
}

V opUnary(Interp &it, const std::string &op, V a) {
	if (op == "-") {
		V r = callMagic(it, a, "$neg$", {});
		return r ? r : vnum(-asNum(a));
	}
	if (op == "+") return a;
	if (op == "~") {
		V r = callMagic(it, a, "$bnot$", {});
		return r ? r : vnum(~(long long)asNum(a));
	}
	if (op == "!") {
		V r = callMagic(it, a, "$not$", {});
		return r ? r : vbool(!a->truthy());
	}
	throw SigilThrow{vnull(), ErrKind::Runtime, "未知一元运算符 " + op};
}

V opIndex(Interp &it, V obj, V idx) {
	(void)it;
	if (auto d = std::dynamic_pointer_cast<DictV>(obj)) {
		V v = d->get(idx);
		if (!v) throw SigilThrow{vnull(), ErrKind::Runtime, "字典里没有键 " + idx->repr()};
		return v;
	}
	if (auto l = std::dynamic_pointer_cast<ListV>(obj)) {
		int i = (int)asNum(idx);
		if (i < 0) i += (int)l->items.size();
		if (i < 0 || i >= (int)l->items.size()) throw SigilThrow{vnull(), ErrKind::Runtime, "下标越界"};
		return l->items[i];
	}
	if (auto s = std::dynamic_pointer_cast<StrV>(obj)) {
		int i = (int)asNum(idx);
		if (i < 0) i += (int)s->value.size();
		if (i < 0 || i >= (int)s->value.size()) throw SigilThrow{vnull(), ErrKind::Runtime, "下标越界"};
		return vstr(std::string(1, s->value[i]));
	}
	throw SigilThrow{vnull(), ErrKind::Type, "该值不支持下标"};
}

V opSlice(Interp &it, V obj, V start, V stop, V step) {
	(void)it;
	auto l = std::dynamic_pointer_cast<ListV>(obj);
	auto s = std::dynamic_pointer_cast<StrV>(obj);
	int len = l ? (int)l->items.size() : s ? (int)s->value.size() : -1;
	if (len < 0) throw SigilThrow{vnull(), ErrKind::Type, "该值不支持切片"};
	int st = step && std::dynamic_pointer_cast<NumV>(step) ? (int)std::static_pointer_cast<NumV>(step)->value : 1;
	if (st == 0) st = 1;
	int from = start && std::dynamic_pointer_cast<NumV>(start) ? (int)std::static_pointer_cast<NumV>(start)->value : (st > 0 ? 0 : len - 1);
	int to = stop && std::dynamic_pointer_cast<NumV>(stop) ? (int)std::static_pointer_cast<NumV>(stop)->value : (st > 0 ? len : -1);
	if (from < 0) from += len;
	if (to < 0) to += len;

	std::vector<V> items;
	std::string out;
	if (st > 0) {
		for (int i = std::max(0, from); i < std::min(len, to); i += st) {
			if (l) items.push_back(l->items[i]);
			else out += s->value[i];
		}
	} else {
		for (int i = std::min(len - 1, from); i > std::max(-1, to); i += st) {
			if (i < 0) break;
			if (l) items.push_back(l->items[i]);
			else out += s->value[i];
		}
	}
	return l ? vlist(items) : vstr(out);
}

void opSetIndex(Interp &it, V obj, V idx, V val) {
	(void)it;
	if (auto d = std::dynamic_pointer_cast<DictV>(obj)) { d->set(idx, val); return; }
	if (auto l = std::dynamic_pointer_cast<ListV>(obj)) {
		int i = (int)asNum(idx);
		if (i < 0) i += (int)l->items.size();
		if (i >= 0 && i < (int)l->items.size()) l->items[i] = val;
		return;
	}
	throw SigilThrow{vnull(), ErrKind::Type, "该值不支持下标赋值"};
}

V opLen(V v) {
	if (auto l = std::dynamic_pointer_cast<ListV>(v)) return vnum((double)l->items.size());
	if (auto s = std::dynamic_pointer_cast<StrV>(v)) return vnum((double)s->value.size());
	if (auto d = std::dynamic_pointer_cast<DictV>(v)) return vnum((double)d->entries.size());
	return vnull();
}

std::string opToString(const V &v) { return v->str(); }

} // namespace sigil
