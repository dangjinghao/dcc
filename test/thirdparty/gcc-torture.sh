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
printf 'extern void abort(void);\n#define __builtin_abort abort\n' >"$work/abort.h"
execdir=$(realpath "$execdir")

# Match the diagnostic and its token, never a keyword elsewhere in the file.
extension_reason() {
    LC_ALL=C awk '
        /^[[:space:]]*\^ / {
            token = substr(prev, index($0, "^"))
            sub(/[^[:alnum:]_].*/, "", token)
            if (++count > 1) next
            if (/\^ function definition is not allowed in this context$/)
                reason = "GNU nested function"
            if (/\^ invalid numeric constant$/ && substr(prev, index($0, "^")) ~ /^[0-9.]+[fF]?[iIjJ][fF]?([^[:alnum:]_]|$)/)
                reason = "imaginary literal"
            if (/\^ unknown attribute$/ &&
                token ~ /^(__)?(noipa|noclone|may_alias|vector_size|mode|optimize|scalar_storage_order|pure|const|used)(__)?$/)
                reason = "GNU attribute " token
            if (/\^ implicit declaration of a function$/ &&
                (token ~ /^__builtin_(abs|add_overflow|bswap64|choose_expr|constant_p|exit|ffs)$/ ||
                 token ~ /^__builtin_(malloc|memcmp|memcpy|memset|mul_overflow|mul_overflow_p)$/ ||
                 token ~ /^__builtin_(offsetof|prefetch|printf|signbit|sprintf|strcmp|strcpy|strlen|strncpy|trap|unreachable)$/))
                reason = "GNU builtin " token
        }
        { prev = $0 }
        END { if (count == 1) print reason }
    '
}

passed=0
skipped=0
xfailed=0
xpassed=0
failed=0
timeouts=0

for src in "${files[@]}"; do
    name=$(basename "$src")
    upstream=0
    case "$(realpath "$src")" in "$execdir"/*) upstream=1 ;; esac
    if [ "$upstream" = 1 ] && grep -q 'dg-' "$src"; then
        dg=$(grep -o 'dg-[A-Za-z0-9_-]*' "$src" | head -n 1)
        skipped=$((skipped + 1))
        echo "SKIP: $name ($dg directive)"
        continue
    fi
    reason=
    # Keep expected-abort classification support; no XFAILs remain.
    expected_abort=0
    if [ "$upstream" = 1 ]; then
        case "$name" in
            20031003-1.c) reason='out-of-range float to int' ;;
            20041218-2.c) reason='GNU variable-length struct member' ;;
            bitfld-3.c|bitfld-5.c|pr32244-1.c|pr34971.c) reason='GCC bit-field precision rules' ;;
        esac
        if [ -n "$reason" ]; then
            skipped=$((skipped + 1))
            echo "SKIP: $name ($reason)"
            continue
        fi
    fi
    bin="$work/${name%.c}"
    cflags=()
    if [ "$upstream" = 1 ] && grep -q '\<__builtin_abort\>' "$src"; then
        cflags=(-include "$work/abort.h")
    fi
    if timeout -k 5 30 "$dcc" "${cflags[@]}" "$src" -lm -o "$bin" >"$work/compile.log" 2>&1; then
        cat "$work/compile.log"
    else
        st=$?
        if [ "$st" -eq 124 ]; then
            timeouts=$((timeouts + 1))
            echo "FAIL: $name (compile timeout, exit $st)"
            cat "$work/compile.log"
            continue
        fi
        if [ "$st" -eq 1 ] && [ "$upstream" = 1 ] && [ "$expected_abort" = 0 ]; then
            # Compilation errors in these regression tests must not become skips.
            case "$name" in
                bf-sign-2.c|pr31448-2.c) ;;
                *) reason=$(extension_reason <"$work/compile.log") ;;
            esac
        fi
        if [ -n "$reason" ]; then
            skipped=$((skipped + 1))
            echo "SKIP: $name ($reason)"
        else
            failed=$((failed + 1))
            echo "FAIL: $name (compile error, exit $st)"
            cat "$work/compile.log"
        fi
        continue
    fi
    if (cd "$work" && timeout -k 5 30 "$bin") >"$work/run.log" 2>&1; then
        if [ "$expected_abort" = 1 ]; then
            xpassed=$((xpassed + 1))
            echo "XPASS: $name (expected runtime exit 134, passed)"
        else
            passed=$((passed + 1))
            echo "PASS: $name"
        fi
    else
        st=$?
        if [ "$st" -eq 124 ]; then
            timeouts=$((timeouts + 1))
            echo "FAIL: $name (run timeout, exit $st)"
            if [ -s "$work/run.log" ]; then cat "$work/run.log"; fi
        elif [ "$expected_abort" = 1 ] && [ "$st" -eq 134 ]; then
            xfailed=$((xfailed + 1))
            echo "XFAIL: $name (runtime exit 134, known promotion issue)"
        else
            failed=$((failed + 1))
            echo "FAIL: $name (run failure, exit $st)"
            if [ -s "$work/run.log" ]; then cat "$work/run.log"; fi
        fi
    fi
done

total=$((passed + skipped + xfailed + xpassed + failed + timeouts))
echo "Summary: $passed/$total passed, $skipped skipped, $xfailed xfailed, $xpassed xpassed, $failed failed, $timeouts timeouts"
if [ $((failed + xpassed + timeouts)) -ne 0 ]; then
    exit 1
fi
