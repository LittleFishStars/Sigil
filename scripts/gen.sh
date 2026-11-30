#!/usr/bin/env bash
# 生成 Sigil 解析器
#   scripts/gen.sh                       → gen/cpp（默认，C++ 实现）
#   scripts/gen.sh java                  → gen/java（用 Java 目标自测语法）
#   scripts/gen.sh cpp src/parser        → 指定输出目录（构建时用）
#   scripts/gen.sh --print-jar    → 只打印 ANTLR jar 路径（给 javac/java 用）
set -euo pipefail

VERSION="4.13.2"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
JAR="${ANTLR_JAR:-$HOME/.local/share/antlr/antlr-${VERSION}-complete.jar}"
# 有些发行版把 antlr 拆成多个 jar，只能通过系统命令调用（如 Debian 的 /usr/bin/antlr4）。
# 设 ANTLR_BIN 后就不用 java -jar。
ANTLR_BIN="${ANTLR_BIN:-}"

ensure_jar() {
	[ -n "$ANTLR_BIN" ] && return
	[ -f "$JAR" ] && return
	echo "下载 ANTLR $VERSION …" >&2
	mkdir -p "$(dirname "$JAR")"
	curl -sSfL -o "$JAR" \
		"https://repo1.maven.org/maven2/org/antlr/antlr4/${VERSION}/antlr4-${VERSION}-complete.jar"
}

case "${1:-cpp}" in
	--print-jar) ensure_jar; echo "$JAR"; exit 0 ;;
esac

TARGET="${1:-cpp}"
OUT="${2:-$ROOT/gen/$TARGET}"
WORK="$ROOT/.gen-src"

ensure_jar
rm -rf "$WORK" "$OUT"
mkdir -p "$WORK" "$OUT"
cp "$ROOT"/grammar/*.g4 "$WORK"/

# grammar 里默认目标写的是 Cpp；换目标时只改副本，源头保持干净。
# 注意 ANTLR 的目标名是大小写敏感的（Java / Python3 / Cpp …），命令行里允许小写简写。
case "$TARGET" in
	typescript) LANG_NAME=TypeScript ;;
	java)       LANG_NAME=Java ;;
	python3)    LANG_NAME=Python3 ;;
	cpp)        LANG_NAME=Cpp ;;
	csharp)     LANG_NAME=CSharp ;;
	javascript) LANG_NAME=JavaScript ;;
	go)         LANG_NAME=Go ;;
	rust)       LANG_NAME=Rust ;;
	swift)      LANG_NAME=Swift ;;
	*)          LANG_NAME="$TARGET" ;;
esac
if [ "$LANG_NAME" != "Cpp" ]; then
	sed -i "s/language = Cpp/language = $LANG_NAME/" "$WORK"/*.g4
fi

gen() { # $1 = grammar 文件名，$2 = 额外 ANTLR 参数
	if [ -n "$ANTLR_BIN" ]; then
		"$ANTLR_BIN" ${2:-} -o "$OUT" -lib "$WORK" "$WORK/$1"
	else
		java -jar "$JAR" ${2:-} -o "$OUT" -lib "$WORK" "$WORK/$1"
	fi
}

# 顺序有讲究：先词法（产出 .tokens），再主语法（读 tokenVocab），最后独立的头文件语言。
# .tokens 会落在 $OUT，而 parser 只在 -lib 目录找它，所以先拷回 $WORK。
gen SigilLexer.g4
cp "$OUT"/SigilLexer.tokens "$WORK"/
gen SigilCore.g4 -visitor
gen SigilHeader.g4

rm -rf "$WORK"
echo "生成完成：$OUT" >&2
