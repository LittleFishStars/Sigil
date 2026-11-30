#!/usr/bin/env bash
# 格式化回归：所有 .sig 文件格式化后 1) 幂等 2) 仍能通过语法解析运行
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BIN="${BIN:-$ROOT/build/sigil-cpp}"
[ -x "$BIN" ] || { echo "先构建：cmake -S src -B build && cmake --build build -j8" >&2; exit 2; }

fail=0
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
for f in "$ROOT"/examples/*.sig "$ROOT"/tests/cases/*.sig; do
	once="$tmp/once.sig"
	twice="$tmp/twice.sig"
	"$BIN" --format < "$f" > "$once" 2>/dev/null || { echo "✗ 格式化失败 $(basename "$f")"; fail=1; continue; }
	"$BIN" --format < "$once" > "$twice" 2>/dev/null
	if ! diff -q "$once" "$twice" > /dev/null; then
		echo "✗ 非幂等 $(basename "$f")"
		fail=1
		continue
	fi
	# 格式化后必须仍能通过解析（语法错误时 --format 会原样返回，此时跳过运行检查）
	if ! cmp -s "$f" "$once"; then
		if ! "$BIN" "$once" > /dev/null 2>&1; then
			echo "✗ 格式化后无法运行 $(basename "$f")"
			fail=1
			continue
		fi
	fi
	echo "✔ $(basename "$f")"
done
exit $fail
