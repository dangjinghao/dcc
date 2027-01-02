#!/bin/bash
repo='https://github.com/libffi/libffi.git'

SCRIPT_DIR="$(dirname "$(realpath "$0")")"
. "$SCRIPT_DIR/common"

# libffi v3.4.8
git_checkout 6a99edb8082f75e523e0d6ebaba42218b80e10c8

work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT

# autoreconf replaces tracked config.guess and config.sub.
srcroot="$work/src"
git checkout-index --all --prefix="$srcroot/"
(cd "$srcroot" && autoreconf -fi)
mkdir "$work/build"
(
    cd "$work/build"
    MAKEINFO=true CC=gcc "$srcroot/configure" --disable-shared --enable-static
    $make CC=gcc MAKEINFO=true
)

test_src="$SCRIPT_DIR/ffi-abi"
includes=(
    -I"$work/build/include"
    -I"$srcroot/include"
    -I"$srcroot/src/x86"
    -I"$work/build"
)

gcc -fno-pie -c "${includes[@]}" -I"$test_src" \
    "$test_src/driver.c" -o "$work/driver.o"
gcc -fno-pie -c -I"$test_src" \
    "$test_src/functions.c" -o "$work/functions-gcc.o"
"$dcc" -c -I"$test_src" \
    "$test_src/functions.c" -o "$work/functions-dcc.o"

for compiler in gcc dcc; do
    gcc -no-pie -o "$work/test-$compiler" "$work/driver.o" \
        "$work/functions-$compiler.o" "$work/build/.libs/libffi.a"
    echo "libffi ABI ($compiler)"
    "$work/test-$compiler"
done

if ! command -v runtest >/dev/null 2>&1; then
    echo "error: runtest not found (dejagnu is required)" >&2
    exit 1
fi

echo "libffi mixed build: dcc objects = prep_cif.o raw_api.o java_raw_api.o closures.o; all other objects remain GCC"
objdir="$work/build/dcc-obj"
mkdir -p "$objdir"
(
    cd "$work/build"
    for name in prep_cif raw_api java_raw_api closures; do
        "$dcc" -DHAVE_CONFIG_H -I. -I"$srcroot" -I"$srcroot/include" \
            -Iinclude -I"$srcroot/src" -c "$srcroot/src/$name.c" \
            -o "$objdir/$name.o"
    done
    ar rcs .libs/libffi.a "$objdir"/*.o
    $make check MAKEINFO=true RUNTESTFLAGS=--target_board=unix/-no-pie
)

summary="$work/build/testsuite/libffi.sum"
if [ ! -f "$summary" ]; then
    echo "error: missing $summary" >&2
    exit 1
fi
grep -q '^PASS:' "$summary" || {
    echo "error: no PASS in $summary" >&2
    exit 1
}
if grep -qE '^(FAIL|ERROR):' "$summary"; then
    echo "error: FAIL or ERROR in $summary" >&2
    exit 1
fi
