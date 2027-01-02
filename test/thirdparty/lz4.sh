#!/bin/bash
repo='https://github.com/lz4/lz4.git'

SCRIPT_DIR="$(dirname "$(realpath "$0")")"
. "$SCRIPT_DIR/common"

# lz4 v1.10.0
git_checkout ebb370ca83af193212df4dcbadcc5d87bc0de2f0

work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT

for compiler in dcc gcc; do
    srcroot="$work/$compiler"
    mkdir -p "$srcroot"
    git checkout-index --all --prefix="$srcroot/"

    if [ "$compiler" = dcc ]; then
        cc="$dcc"
    else
        cc=gcc
    fi
    $make -C "$srcroot/programs" CC="$cc" lz4
    $make -C "$srcroot/tests" CC="$cc" fuzzer frametest

    echo "lz4 tests ($compiler)"
    (
        cd "$srcroot"
        ./tests/fuzzer -i1
        ./tests/fuzzer -s1234 -i128
        ./tests/frametest -s1234 -i128
    )
done

empty="$work/empty"
: > "$empty"

mixed="$work/mixed"
{
    cat "$work/dcc/lib/lz4.c"
    head -c 2097152 /dev/zero
    cat "$work/dcc/lib/lz4hc.c"
    head -c 2097152 /dev/zero
    cat "$work/dcc/programs/lz4io.c"
    head -c 2097152 /dev/zero
} > "$mixed"

check_cli() {
    input="$1"
    name="$2"
    for compress in dcc gcc; do
        for decompress in dcc gcc; do
            echo "lz4 CLI ($name): $compress -> $decompress"
            rm -f "$work/test.lz4" "$work/test.out"
            "$work/$compress/programs/lz4" -f "$input" "$work/test.lz4"
            "$work/$decompress/programs/lz4" -d -f "$work/test.lz4" "$work/test.out"
            cmp "$input" "$work/test.out"
        done
    done
}

check_cli "$empty" empty
check_cli "$mixed" mixed
