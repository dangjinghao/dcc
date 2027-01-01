#!/bin/bash
repo='https://github.com/gcc-mirror/gcc.git'

SCRIPT_DIR="$(dirname "$(realpath "$0")")"
. "$SCRIPT_DIR/common"

expected=04696df09633baf97cdbbdd6e9929b9d472161d3
dir="$COMMON_DIR/gcc"

if [ ! -e "$dir" ]; then
    git clone --filter=blob:none --depth=1 \
        --branch releases/gcc-14.2.0 --single-branch --no-checkout \
        "$repo" "$dir" || exit 1
    # Three execute tests include sources outside their own suite.
    git -C "$dir" sparse-checkout set --no-cone \
        '/gcc/testsuite/gcc.c-torture/execute/*' \
        /gcc/testsuite/gcc.dg/pr98304-1.c \
        /gcc/testsuite/gcc.dg/tree-ssa/pr105777.c \
        /gcc/testsuite/gcc.dg/tree-ssa/pr30314.c
    git -C "$dir" checkout --detach HEAD || exit 1
fi
head=$(git -C "$dir" rev-parse --verify 'HEAD^{commit}') || {
    echo "error: gcc: failed to resolve HEAD" >&2
    exit 1
}
if [ "$head" != "$expected" ]; then
    echo "error: gcc: HEAD is $head, expected $expected" >&2
    exit 1
fi

execdir="$dir/gcc/testsuite/gcc.c-torture/execute"
test -f "$execdir/bitfld-1.c" || { echo "Missing execute suite" >&2; exit 1; }
if [ "$#" -gt 0 ]; then
    files=()
    for arg in "$@"; do
        if [ -f "$arg" ]; then
            files+=("$arg")
        elif [ -f "$execdir/$arg" ]; then
            files+=("$execdir/$arg")
        else
            echo "error: gcc-torture: no such test file: $arg" >&2
            exit 1
        fi
    done
else
    files=("$execdir"/*.c)
fi

work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT
ulimit -c 0

passed=0
compile_errors=0
run_failures=0
timeouts=0
skipped=0

for src in "${files[@]}"; do
    if grep -q 'dg-' "$src"; then
        skipped=$((skipped + 1))
        continue
    fi
    name=$(basename "$src")
    bin="$work/${name%.c}"
    if timeout -k 5 30 "$dcc" "$src" -lm -o "$bin" >"$work/compile.log" 2>&1; then
        cat "$work/compile.log"
    else
        st=$?
        if [ "$st" -eq 124 ]; then
            timeouts=$((timeouts + 1))
            echo "COMPILE TIMEOUT: $name (exit $st)"
        else
            compile_errors=$((compile_errors + 1))
            echo "COMPILE ERROR: $name (exit $st)"
        fi
        cat "$work/compile.log"
        continue
    fi
    if (cd "$work" && timeout -k 5 30 "$bin") >"$work/run.log" 2>&1; then
        passed=$((passed + 1))
    else
        st=$?
        if [ "$st" -eq 124 ]; then
            timeouts=$((timeouts + 1))
            echo "TIMEOUT: $name (exit $st)"
        else
            run_failures=$((run_failures + 1))
            echo "RUN FAILURE: $name (exit $st)"
        fi
        if [ -s "$work/run.log" ]; then
            cat "$work/run.log"
        fi
    fi
done

total=$((passed + compile_errors + run_failures + timeouts))
echo "Summary: $passed/$total passed, $compile_errors compile errors, $run_failures run failures, $timeouts timeouts, $skipped skipped"
if [ $((compile_errors + run_failures + timeouts)) -ne 0 ]; then
    exit 1
fi
