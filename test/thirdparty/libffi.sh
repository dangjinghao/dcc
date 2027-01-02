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
