#!/usr/bin/env bash
# 生成 Sigil 解析器
#   scripts/gen.sh               → gen/typescript（默认）
#   scripts/gen.sh java          → gen/java
#   scripts/gen.sh typescript src/parser → 指定输出目录（构建时用）
#   scripts/gen.sh --print-jar    → 只打印 ANTLR jar 路径（给 javac/java 用）
set -euo pipefail

VERSION="4.13.2"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
JAR="${ANTLR_JAR:-$HOME/.local/share/antlr/antlr-${VERSION}-complete.jar}"

ensure_jar() {
	[ -f "$JAR" ] && return
	echo "下载 ANTLR $VERSION …" >&2
	mkdir -p "$(dirname "$JAR")"
	curl -sSfL -o "$JAR" \
		"https://repo1.maven.org/maven2/org/antlr/antlr4/${VERSION}/antlr4-${VERSION}-complete.jar"
}

case "${1:-typescript}" in
	--print-jar) ensure_jar; echo "$JAR"; exit 0 ;;
esac

TARGET="${1:-typescript}"
OUT="${2:-$ROOT/gen/$TARGET}"
WORK="$ROOT/.gen-src"

ensure_jar
rm -rf "$WORK" "$OUT"
mkdir -p "$WORK" "$OUT"
cp "$ROOT"/grammar/*.g4 "$WORK"/

# grammar 里默认目标写的是 TypeScript；要别的目标就改副本，源头保持干净。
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
if [ "$LANG_NAME" != "TypeScript" ]; then
	sed -i "s/language = TypeScript/language = $LANG_NAME/" "$WORK"/*.g4
fi

gen() { # $1 = grammar 文件名，$2 = 额外 ANTLR 参数
	java -jar "$JAR" ${2:-} -o "$OUT" -lib "$WORK" "$WORK/$1"
}

# 顺序有讲究：先词法（产出 .tokens），再主语法（读 tokenVocab），最后独立的头文件语言。
# .tokens 会落在 $OUT，而 parser 只在 -lib 目录找它，所以先拷回 $WORK。
gen SigilLexer.g4
cp "$OUT"/SigilLexer.tokens "$WORK"/
gen SigilCore.g4 -visitor
gen SigilHeader.g4

rm -rf "$WORK"
echo "生成完成：$OUT" >&2
