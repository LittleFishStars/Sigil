#!/usr/bin/env bash
# 跑 tests/cases/*.sig，对比同名 .out 期望输出
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BIN="${BIN:-$ROOT/build-cpp/sigil-cpp}"
[ -x "$BIN" ] || { echo "先构建：cmake -S src-cpp -B build-cpp && cmake --build build-cpp -j8" >&2; exit 2; }
fail=0
for f in "$ROOT"/tests/cases/*.sig; do
	base="${f%.sig}"
	extra=""
	[ -f "$base.args" ] && extra=$(cat "$base.args")
	# shellcheck disable=SC2086
	got=$("$BIN" "$f" $extra 2>&1 | sed "s|$ROOT/||")
	if [ -f "$base.out" ]; then
		want=$(cat "$base.out")
		if [ "$got" != "$want" ]; then
			echo "✖ $(basename "$f")"
			diff <(echo "$want") <(echo "$got") | head -10
			fail=1
		else
			echo "✔ $(basename "$f")"
		fi
	else
		echo "· $(basename "$f")（无期望输出，仅确认能跑）"
		echo "$got" > /dev/null
	fi
done
exit $fail
