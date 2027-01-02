#!/bin/bash
repo='https://git.musl-libc.org/git/musl'

SCRIPT_DIR="$(dirname "$(realpath "$0")")"
. "$SCRIPT_DIR/common"

# musl v1.2.5
git_checkout 0784374d561435f7c787a555aeab8ede699ed298

src=$PWD
work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT

cd "$work"

CC=gcc "$src/configure" --target=x86_64-linux-musl --disable-shared --prefix="$work/prefix"
$make AR=ar RANLIB=ranlib

mkdir -p "$work/dcc-obj"
dcc_objs=()
for f in \
    stdlib/bsearch \
    stdlib/div \
    stdlib/atoi \
    string/strspn \
    string/strcspn \
    string/strstr \
    string/memcmp \
    string/strlen
do
    obj="$work/dcc-obj/${f//\//-}.o"
    "$dcc" -D_XOPEN_SOURCE=700 \
        -I"$src/arch/x86_64" \
        -I"$src/arch/generic" \
        -Iobj/src/internal \
        -I"$src/src/include" \
        -I"$src/src/internal" \
        -Iobj/include \
        -I"$src/include" \
        -c "$src/src/$f.c" \
        -o "$obj"
    dcc_objs+=("$obj")
done

check_src="$SCRIPT_DIR/musl-check.c"

for check_cc in gcc dcc; do
    check_obj="$work/check-$check_cc.o"
    if [ "$check_cc" = gcc ]; then
        gcc -nostdinc -fno-builtin \
            -Iobj/include \
            -I"$src/include" \
            -c "$check_src" \
            -o "$check_obj"
    else
        "$dcc" \
            -Iobj/include \
            -I"$src/include" \
            -c "$check_src" \
            -o "$check_obj"
    fi

    for lib in gcc mixed; do
        out="$work/check-$check_cc-$lib"
        objects=()
        if [ "$lib" = mixed ]; then
            # Resolve the selected symbols before searching the GCC-built archive.
            objects=("${dcc_objs[@]}")
        fi
        gcc -static -nostdlib -no-pie lib/crt1.o lib/crti.o "$check_obj" \
            "${objects[@]}" lib/libc.a -lgcc lib/crtn.o -o "$out"

        echo "musl check: $check_cc check, $lib libc"
        "$out"
    done
done
