#!/bin/bash
# Cross-check SysV ABI objects from dcc, GCC and Clang without libffi.
set -eu

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
dcc="${dcc:-$PROJECT_ROOT/build/dcc}"

clang="${clang:-}"
if [ -z "$clang" ]; then
  if command -v clang >/dev/null 2>&1; then
    clang=clang
  elif command -v clang-19 >/dev/null 2>&1; then
    clang=clang-19
  else
    echo "error: neither clang nor clang-19 found" >&2
    exit 1
  fi
fi

src_dir="$SCRIPT_DIR/ffi-abi"
work="$(mktemp -d)" || exit 1
trap 'rm -rf "$work"' EXIT

declare -A compiler=(
  [gcc]=gcc
  [dcc]="$dcc"
  [clang]="$clang"
)
compilers=(gcc dcc clang)

# Compile each translation unit once per compiler, then mix objects at link.
for name in "${compilers[@]}"; do
  tool="${compiler[$name]}"
  flags=(-I"$src_dir")
  if [ "$name" != dcc ]; then
    flags+=(-fno-pie)
  fi
  "$tool" -c "${flags[@]}" "$src_dir/native-caller.c" \
    -o "$work/caller-$name.o" || exit 1
  "$tool" -c "${flags[@]}" "$src_dir/native-callee.c" \
    -o "$work/callee-$name.o" || exit 1
  "$tool" -c "${flags[@]}" "$src_dir/functions.c" \
    -o "$work/functions-$name.o" || exit 1
done

status=0
for caller in "${compilers[@]}"; do
  for callee in "${compilers[@]}"; do
    bin="$work/abi-$caller-$callee"
    if ! gcc -no-pie -o "$bin" "$work/caller-$caller.o" \
        "$work/functions-$callee.o" "$work/callee-$callee.o"; then
      echo "FAIL caller=$caller callee=$callee (link)"
      status=1
      continue
    fi
    if ! "$bin"; then
      echo "FAIL caller=$caller callee=$callee (run)"
      status=1
      continue
    fi
    echo "PASS caller=$caller callee=$callee"
  done
done
exit "$status"
