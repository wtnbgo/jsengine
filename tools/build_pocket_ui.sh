#!/bin/sh
# PocketJS の UI (samples/*/ui、 pocket/ui/*) を .pkb にコンパイルする (Linux / macOS 用。 Windows は build_pocket_ui.ps1)
#
# 使い方: tools/build_pocket_ui.sh <pocketjs の checkout> [ui フォルダ] [出力 .pkb]
#   例:   tools/build_pocket_ui.sh ../pocketjs samples/pocket_showcase/ui data/pocket/showcase.pkb
# 要るもの: bun、 PocketJS (文字計測の口を足した fork: https://github.com/wamsoft/pocketjs の krkrz-text-provider)
set -eu
if [ $# -lt 1 ]; then
    echo "usage: $0 <pocketjs checkout> [ui dir] [out.pkb]" >&2
    exit 2
fi
root=$(cd "$(dirname "$0")/.." && pwd)
pocketjs=$(cd "$1" && pwd)
ui="$root/${2:-samples/pocket_hello/ui}"
out="${3:-samples/pocket_hello/hello.pkb}"
case "$out" in /*) ;; *) out="$root/$out" ;; esac

cd "$ui"
bun install --silent
# @pocketjs/framework は PocketJS の checkout をそのまま使う (npm の版は文字計測の口を持たないため)
fw="$ui/node_modules/@pocketjs/framework"
if [ ! -e "$fw" ]; then
    mkdir -p "$(dirname "$fw")"
    ln -s "$pocketjs" "$fw"
fi
# 縮めて出す (縮めないと、 束ねた JS に checkout のローカルパスがコメントで残り、 それが .pkb に入る)
POCKETJS_MINIFY=1 bun "$pocketjs/tools/pocket.ts" compile --config pocket.host.config.ts
built=$(ls "$ui"/dist/*.pkb 2>/dev/null | head -n 1)
if [ -z "$built" ]; then
    echo "no .pkb produced in $ui/dist" >&2
    exit 1
fi
cp "$built" "$out"
echo "wrote $out"
