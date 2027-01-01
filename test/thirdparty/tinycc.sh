#!/bin/bash
repo='https://github.com/TinyCC/tinycc.git'

SCRIPT_DIR="$(dirname "$(realpath "$0")")"
. "$SCRIPT_DIR/common"

git_checkout df67d8617b7d1d03a480a28f9f901848ffbfb7ec

./configure --cc=$dcc
$make clean
$make
# CFLAGS="-fpermissive -fno-strict-aliasing" is needed to compile the test suite in gcc 16
make CC="cc -no-pie" CFLAGS="-fpermissive -fno-strict-aliasing -I.." test
