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

# Match a diagnostic line and, when given, its source line.
diag() {
    DIAG_RE="$1" SRC_RE="${2:-}" awk '
        $0 ~ ENVIRON["DIAG_RE"] &&
            (ENVIRON["SRC_RE"] == "" || prev ~ ENVIRON["SRC_RE"]) { ok = 1; exit }
        { prev = $0 }
        END { exit !ok }
    ' "$work/compile.log"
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
    xfail_compile=0
    xfail_run=0
    if [ "$upstream" = 1 ]; then
        case "$name" in
            20031003-1.c) reason='out-of-range float to int' ;;
            20041218-2.c) reason='GNU variable-length struct member' ;;
            bitfld-3.c|bitfld-5.c|pr32244-1.c|pr34971.c) reason='GCC bit-field precision rules' ;;
            20020320-1.c) xfail_compile=1 ;;
            991014-1.c) xfail_run=1 ;;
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
        if [ "$st" -eq 1 ] && [ "$upstream" = 1 ]; then
            if [ "$xfail_compile" = 1 ] &&
                diag '\^ not an lvalue$' 'struct large temp[34]'; then
                xfailed=$((xfailed + 1))
                echo "XFAIL: $name (compile error, known aggregate statement expression issue)"
                continue
            fi
            case "$name" in
                # Keep regression tests from becoming skips.
                bf-sign-2.c|pr31448-2.c|991014-1.c|20020320-1.c) ;;
                # K&R old-style definitions; 960512-1.c is complex below.
                20000112-1.c|20000808-1.c|20001026-1.c|20000815-1.c|20000914-1.c)
                    if diag "\^ expected ','$"; then reason='K&R old-style definition'; fi ;;
                920604-1.c|931005-1.c|941015-1.c|941021-1.c|941025-1.c|960209-1.c|960419-1.c|960513-1.c|960608-1.c|960909-1.c|961026-1.c|970923-1.c|980506-1.c|980506-3.c|980526-3.c|920501-2.c|920501-6.c|920922-1.c|921112-1.c|conversion.c|pending-4.c)
                    if diag "\^ expected ','$"; then reason='K&R old-style definition'; fi ;;
                20000314-3.c|20000726-1.c|20170401-2.c)
                    if diag '\^ conflicting types for (attr_eq|adjust_xy)$'; then
                        reason='K&R old-style definition'
                    fi ;;
                # Missing GCC predefined macros, including shift #error cases.
                ashldi-1.c|ashrdi-1.c|lshrdi-1.c)
                    if diag '#error "Update the test case\.?'; then
                        reason='missing GCC predefined macro (shift #error)'
                    fi ;;
                20180112-1.c|20111208-1.c|20230630-3.c|20230630-4.c|memchr-1.c|pr15296.c|pr42833.c|pr71626-1.c|pr81913.c|pr83362.c|pr22098-1.c|pr22098-2.c|pr22098-3.c|pr58209.c|pr71083.c|return-addr.c)
                    if diag "\^ expected ','$" '__[A-Z0-9_]+_TYPE__'; then
                        reason='missing GCC predefined macro'
                    fi ;;
                20020506-1.c|20050104-1.c|pr50865.c|loop-2e.c)
                    if diag '\^ undefined variable$' '__LONG_LONG_MAX__'; then
                        reason='missing GCC predefined macro (__LONG_LONG_MAX__)'
                    fi ;;
                pr23941.c)
                    if diag '\^ undefined variable$' '__FLT_MIN__'; then
                        reason='missing GCC predefined macro (__FLT_MIN__)'
                    fi ;;
                pr91597.c)
                    if diag '\^ undefined variable$' '__UINTPTR_TYPE__'; then
                        reason='missing GCC predefined macro (__UINTPTR_TYPE__)'
                    fi ;;
                # Extended asm.
                20001009-2.c|20071211-1.c|960312-1.c|990130-1.c|pr114552.c|pr38533.c|pr40022.c|pr40657.c|pr41239.c|pr43385.c|pr43560.c|pr45695.c|pr52286.c|pr65053-2.c|pr69320-2.c|pr79737-2.c)
                    if diag "\^ expected '\)'$" 'asm'; then reason='extended asm'; fi ;;
                # GNU attribute placement.
                20040625-1.c|20101013-1.c|pr33870.c|pr33870-1.c|pr34176.c|pr34415.c|pr40579.c|pr41463.c|pr41750.c|pr43008.c)
                    if diag '\^ name omitted$' '__attribute__'; then
                        reason='GNU attribute placement'
                    fi ;;
                bf-pack-1.c)
                    if diag "\^ expected ','$" '__attribute__'; then
                        reason='GNU attribute placement'
                    fi ;;
                # complex
                960512-1.c)
                    if diag "\^ expected ','$"; then reason='complex'; fi ;;
                20020227-1.c|20020411-1.c|pr38969.c|pr42248.c|pr56837.c)
                    if diag "\^ expected ','$" '[Cc]omplex'; then reason='complex'; fi ;;
                20030910-1.c|complex-4.c)
                    if diag '\^ undefined variable$' 'complex'; then reason='complex'; fi ;;
                # Old GNU colon initializers.
                991228-1.c|compndlit-1.c|struct-ini-4.c)
                    if diag '\^ undefined variable$' '[[:alnum:]_][[:alnum:]_]*:'; then
                        reason='old GNU colon initializer'
                    fi ;;
                20041212-1.c)
                    if diag '\^ (incompatible pointer types in assignment|invalid pointer comparison: incompatible pointer types)$'; then
                        reason='function pointer and void * compatibility'
                    fi ;;
                20060110-1.c|20060110-2.c)
                    if diag '\^ invalid left shift$' '<<'; then
                        reason='signed left shift overflow'
                    fi ;;
                pr103209.c)
                    if diag '\^ parameter name omitted$'; then
                        reason='unnamed parameter'
                    fi ;;
                pr19687.c)
                    if diag '\^ expected a primary expression$' '= *\{\}'; then
                        reason='empty initializer'
                    fi ;;
                *)
                    reason=$(extension_reason <"$work/compile.log") ;;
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
        if [ "$xfail_compile" = 1 ] || [ "$xfail_run" = 1 ]; then
            xpassed=$((xpassed + 1))
            echo "XPASS: $name (unexpectedly passed)"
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
        elif [ "$xfail_run" = 1 ] && [ "$st" -eq 134 ]; then
            xfailed=$((xfailed + 1))
            echo "XFAIL: $name (runtime exit 134, known huge object issue)"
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
