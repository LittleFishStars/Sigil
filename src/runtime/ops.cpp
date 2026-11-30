#include "interp.hpp"
#include <algorithm>
#include <cmath>

namespace sigil {

/* ── 数值辅助：整数走 BigInt，浮点走 double ── */
static std::shared_ptr<NumV> num(V v) { return std::dynamic_pointer_cast<NumV>(v); }
static bool isNum(V v) { return num(v) != nullptr; }
static bool isInt(V v) { auto n = num(v); return n && n->isInt; }
static bool isStr(V v) { return std::dynamic_pointer_cast<StrV>(v) != nullptr; }
static std::string asStr(V v) { return std::static_pointer_cast<StrV>(v)->value; }

static double asDbl(V v) {
	auto n = num(v);
	if (!n) throw SigilThrow{vnull(), ErrKind::Type, "需要数字，得到 " + v->typeName()};
	return n->asDouble();
}
static BigInt asInt(V v) {
	auto n = num(v);
	if (!n) throw SigilThrow{vnull(), ErrKind::Type, "需要数字，得到 " + v->typeName()};
	return n->isInt ? n->iv : BigInt((long long)n->dv);
}
static long long asLong(V v) {
	auto n = num(v);
	if (!n) throw SigilThrow{vnull(), ErrKind::Type, "需要数字，得到 " + v->typeName()};
	return n->asLong();
}

/* Python 语义：向下取整的整除与取模 */
static BigInt floorDiv(const BigInt &a, const BigInt &b) {
	if (b == 0) throw SigilThrow{vnull(), ErrKind::Runtime, "除以零"};
	BigInt q = a / b, r = a % b;
	if (r != 0 && ((r < 0) != (b < 0))) q -= 1;
	return q;
}
static BigInt floorMod(const BigInt &a, const BigInt &b) {
	if (b == 0) throw SigilThrow{vnull(), ErrKind::Runtime, "取模零"};
	BigInt r = a % b;
	if (r != 0 && ((r < 0) != (b < 0))) r += b;
	return r;
}
static BigInt powBig(BigInt base, BigInt exp) {
	if (exp < 0) throw SigilThrow{vnull(), ErrKind::Runtime, "整数幂的指数不能为负"};
	if (exp > 1000000) throw SigilThrow{vnull(), ErrKind::Runtime, "指数过大"};
	BigInt r = 1;
	unsigned long long e = static_cast<unsigned long long>(exp);
	while (e) {
		if (e & 1) r *= base;
		base *= base;
		e >>= 1;
	}
	return r;
}

static V callMagic(Interp &it, V recv, const std::string &name, const std::vector<V> &args) {
	V m = recv->getAttr(name);
	if (!m || !std::dynamic_pointer_cast<FuncV>(m)) return nullptr;
	return it.callMethod(m, recv, args);
}

V opBinary(Interp &it, const std::string &op, V a, V b) {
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

	const bool ints = isInt(a) && isInt(b);

	if (op == "+") {
		if (isStr(a) || isStr(b)) return vstr(a->str() + b->str());
		if (auto la = std::dynamic_pointer_cast<ListV>(a))
			if (auto lb = std::dynamic_pointer_cast<ListV>(b)) {
				std::vector<V> items = la->items;
				items.insert(items.end(), lb->items.begin(), lb->items.end());
				return vlist(items);
			}
		if (ints) return vint(asInt(a) + asInt(b));
		return vnum(asDbl(a) + asDbl(b));
	}
	if (op == "-") return ints ? vint(asInt(a) - asInt(b)) : vnum(asDbl(a) - asDbl(b));
	if (op == "*") {
		if (isStr(a) && isNum(b)) {
			std::string s;
			for (long long i = 0, n = asLong(b); i < n; i++) s += asStr(a);
			return vstr(s);
		}
		return ints ? vint(asInt(a) * asInt(b)) : vnum(asDbl(a) * asDbl(b));
	}
	if (op == "/") {
		// Python 语义：真除法总是浮点
		double d = asDbl(b);
		if (d == 0) throw SigilThrow{vnull(), ErrKind::Runtime, "除以零"};
		return vnum(asDbl(a) / d);
	}
	if (op == "//") {
		if (ints) return vint(floorDiv(asInt(a), asInt(b)));
		double d = asDbl(b);
		if (d == 0) throw SigilThrow{vnull(), ErrKind::Runtime, "除以零"};
		return vnum(std::floor(asDbl(a) / d));
	}
	if (op == "%") {
		if (ints) return vint(floorMod(asInt(a), asInt(b)));
		double d = asDbl(b);
		if (d == 0) throw SigilThrow{vnull(), ErrKind::Runtime, "取模零"};
		double r = std::fmod(asDbl(a), d);
		if (r != 0 && ((r < 0) != (d < 0))) r += d;
		return vnum(r);
	}
	if (op == "%%") return vnum(std::fmod(asDbl(a), asDbl(b)));
	if (op == "**") {
		if (ints && asInt(b) >= 0) return vint(powBig(asInt(a), asInt(b)));
		return vnum(std::pow(asDbl(a), asDbl(b)));
	}
	if (op == "&" || op == "|" || op == "^" || op == "<<" || op == ">>" || op == ">>>") {
		if (ints) {
			BigInt x = asInt(a), y = asInt(b);
			if (op == "&") return vint(x & y);
			if (op == "|") return vint(x | y);
			if (op == "^") return vint(x ^ y);
			long long sh = y.convert_to<long long>();
			if (sh < 0) throw SigilThrow{vnull(), ErrKind::Runtime, "移位数不能为负"};
			if (op == "<<") return vint(x << sh);
			if (op == ">>") return vint(x >> sh);
			return vint(x >> sh); // 逻辑右移对非负整数与算术右移一致
		}
		long long x = (long long)asDbl(a), y = (long long)asDbl(b);
		if (op == "&") return vnum(x & y);
		if (op == "|") return vnum(x | y);
		if (op == "^") return vnum(x ^ y);
		if (op == "<<") return vnum(x << y);
		if (op == ">>") return vnum(x >> y);
		return vnum((unsigned long long)x >> (unsigned long long)y);
	}
	if (op == "==") return vbool(a->equals(b));
	if (op == "===") return vbool(a == b);
	if (op == "!=") return vbool(!a->equals(b));
	if (op == "<" || op == "<=" || op == ">" || op == ">=") {
		int cmp = 0;
		if (isNum(a) && isNum(b)) {
			if (ints) cmp = asInt(a) < asInt(b) ? -1 : (asInt(a) > asInt(b) ? 1 : 0);
			else cmp = asDbl(a) < asDbl(b) ? -1 : (asDbl(a) > asDbl(b) ? 1 : 0);
		} else if (isStr(a) && isStr(b)) cmp = asStr(a).compare(asStr(b));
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
		if (r) return r;
		if (isInt(a)) {
			BigInt v = asInt(a);
			BigInt neg = -v; // 显式构造，避免表达式模板走错重载
			return vint(neg);
		}
		return vnum(-asDbl(a));
	}
	if (op == "+") return a;
	if (op == "~") {
		V r = callMagic(it, a, "$bnot$", {});
		if (r) return r;
		if (isInt(a)) {
			BigInt v = asInt(a);
			BigInt inv = ~v;
			return vint(inv);
		}
		return vnum(~(long long)asDbl(a));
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
		return v ? v : vnull();
	}
	if (auto l = std::dynamic_pointer_cast<ListV>(obj)) {
		long long i = asLong(idx);
		if (i < 0) i += (long long)l->items.size();
		if (i < 0 || i >= (long long)l->items.size()) throw SigilThrow{vnull(), ErrKind::Runtime, "下标越界"};
		return l->items[(size_t)i];
	}
	if (auto s = std::dynamic_pointer_cast<StrV>(obj)) {
		long long i = asLong(idx);
		if (i < 0) i += (long long)s->value.size();
		if (i < 0 || i >= (long long)s->value.size()) throw SigilThrow{vnull(), ErrKind::Runtime, "下标越界"};
		return vstr(std::string(1, s->value[(size_t)i]));
	}
	throw SigilThrow{vnull(), ErrKind::Type, "该值不支持下标"};
}

V opSlice(Interp &it, V obj, V start, V stop, V step) {
	(void)it;
	auto l = std::dynamic_pointer_cast<ListV>(obj);
	auto s = std::dynamic_pointer_cast<StrV>(obj);
	long long len = l ? (long long)l->items.size() : s ? (long long)s->value.size() : -1;
	if (len < 0) throw SigilThrow{vnull(), ErrKind::Type, "该值不支持切片"};
	long long st = step && isNum(step) ? asLong(step) : 1;
	if (st == 0) st = 1;
	long long from = start && isNum(start) ? asLong(start) : (st > 0 ? 0 : len - 1);
	long long to = stop && isNum(stop) ? asLong(stop) : (st > 0 ? len : -1);
	if (from < 0) from += len;
	if (to < 0) to += len;

	std::vector<V> items;
	std::string out;
	if (st > 0) {
		for (long long i = std::max(0LL, from); i < std::min(len, to); i += st) {
			if (l) items.push_back(l->items[(size_t)i]);
			else out += s->value[(size_t)i];
		}
	} else {
		for (long long i = std::min(len - 1, from); i > std::max(-1LL, to); i += st) {
			if (i < 0) break;
			if (l) items.push_back(l->items[(size_t)i]);
			else out += s->value[(size_t)i];
		}
	}
	return l ? vlist(items) : vstr(out);
}

void opSetIndex(Interp &it, V obj, V idx, V val) {
	(void)it;
	if (auto d = std::dynamic_pointer_cast<DictV>(obj)) { d->set(idx, val); return; }
	if (auto l = std::dynamic_pointer_cast<ListV>(obj)) {
		long long i = asLong(idx);
		if (i < 0) i += (long long)l->items.size();
		if (i >= 0 && i < (long long)l->items.size()) l->items[(size_t)i] = val;
		return;
	}
	throw SigilThrow{vnull(), ErrKind::Type, "该值不支持下标赋值"};
}

V opLen(V v) {
	if (auto l = std::dynamic_pointer_cast<ListV>(v)) return vint((long long)l->items.size());
	if (auto s = std::dynamic_pointer_cast<StrV>(v)) return vint((long long)s->value.size());
	if (auto d = std::dynamic_pointer_cast<DictV>(v)) return vint((long long)d->entries.size());
	return vnull();
}

std::string opToString(const V &v) { return v->str(); }

} // namespace sigil
