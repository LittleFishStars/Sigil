#!/usr/bin/env bash
# 宿主桥回归：同 token 顺序、异 token 并发、无 token 独立
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BIN="${BIN:-$ROOT/build/sigil-cpp}"
[ -x "$BIN" ] || { echo "先构建：cmake -S src -B build && cmake --build build -j8" >&2; exit 2; }

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
cat > "$tmp/bot.sig" <<'SIG'
when @slow(tag) {
    for let i = 0; i < 20000; i++ { };
    @emit('done', tag);
};
SIG
fail=0

# 1) 同 token：三个事件必须按投递顺序完成
out=$(printf '{"event":"slow","token":"g1","args":["A"]}\n{"event":"slow","token":"g1","args":["B"]}\n{"event":"slow","token":"g1","args":["C"]}\n' \
	| "$BIN" --serve "$tmp/bot.sig" | grep -o '"done","[ABC]"' | tr '\n' ' ')
if [ "$out" = '"done","A" "done","B" "done","C" ' ]; then
	echo "✔ 同 token 顺序执行"
else
	echo "✗ 同 token 顺序错误：$out"; fail=1
fi

# 2) 不同 token：两个事件都应完成
out=$(printf '{"event":"slow","token":"g1","args":["A"]}\n{"event":"slow","token":"g2","args":["B"]}\n' \
	| "$BIN" --serve "$tmp/bot.sig" | grep -c '"done"')
if [ "$out" = "2" ]; then echo "✔ 异 token 并发执行"; else echo "✗ 异 token 完成数 $out"; fail=1; fi

# 3) 无 token：两个事件都独立完成
out=$(printf '{"event":"slow","args":["X"]}\n{"event":"slow","args":["Y"]}\n' \
	| "$BIN" --serve "$tmp/bot.sig" | grep -c '"done"')
if [ "$out" = "2" ]; then echo "✔ 无 token 独立执行"; else echo "✗ 无 token 完成数 $out"; fail=1; fi

# 4) 启动只注册：顶层普通语句不执行
cat > "$tmp/top.sig" <<'SIG'
@emit('不该执行');
when @ping { @emit('pong'); };
SIG
out=$(printf '{"event":"ping","args":[]}\n' | "$BIN" --serve "$tmp/top.sig")
if echo "$out" | grep -q "不该执行"; then echo "✗ 顶层语句被执行了"; fail=1; else echo "✔ 启动只注册声明"; fi

exit $fail
