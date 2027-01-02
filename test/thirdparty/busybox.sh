#!/bin/bash
repo='https://git.busybox.net/busybox'

SCRIPT_DIR="$(dirname "$(realpath "$0")")"
. "$SCRIPT_DIR/common"

# busybox 1.37.0
git_checkout be7d1b7b1701d225379bc1665487ed0871b592a5

work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT

mkdir -p "$work/gcc"
git checkout-index --all --prefix="$work/gcc/"

cd "$work/gcc"
make allnoconfig
sed -Ei "s/^# CONFIG_(CAT|WC|SORT|TR|CUT|HEAD|TAIL|UNIQ|ECHO|BASENAME|DIRNAME|CMP|GREP|BUSYBOX|SHOW_USAGE) is not set$/CONFIG_\\1=y/" .config
make oldconfig </dev/null
$make CC=gcc

# Keep the full gcc build as the reference in "$work/gcc/busybox".
mkdir ../mixed
# In this x86_64 allnoconfig build len_and_sockaddr has no tail padding,
# so sizeof - sizeof(u) equals offsetof(len_and_sockaddr, u).
sed -e 's/FILEUTILS_IGNORE_CHMOD_ERR = 1 << 31,/FILEUTILS_IGNORE_CHMOD_ERR = 1U << 31,/' \
    -e 's/offsetof(len_and_sockaddr, u)/sizeof(len_and_sockaddr) - sizeof(((len_and_sockaddr *)0)->u)/' \
    include/libbb.h > ../mixed/libbb.h

for f in coreutils/{basename,cat,cut,dirname,echo,head,sort,tail,tr,uniq,wc} editors/cmp findutils/grep; do
    "$dcc" -I../mixed -Iinclude -Ilibbb -include include/autoconf.h -D_GNU_SOURCE -DNDEBUG '-DBB_VER="1.37.0"' -c "$f.c" -o ../mixed/${f##*/}.o
done
gcc -no-pie -o ../mixed/busybox applets/built-in.o ../mixed/*.o -Wl,--start-group */lib.a */*/lib.a -Wl,--end-group

cd "$work"

printf '10\n2\n2\n1\n' > lines
printf 'alpha beta\ngamma delta\n' > fields
printf 'foo bar\nfoo baz\n' > match
printf 'abc\n' > one
printf 'abd\n' > two
printf 'hello world\n' > tr-input

export LC_ALL=C

check() {
    local label=$1 want=$2 input=$3 ref_status=0 mix_status=0
    shift 3
    ./gcc/busybox "$@" < "$input" > ref.out 2>ref.err || ref_status=$?
    ./mixed/busybox "$@" < "$input" > mix.out 2>mix.err || mix_status=$?
    if [ "$ref_status" -ne "$want" ] || [ "$mix_status" -ne "$want" ] ||
       ! cmp ref.out mix.out || ! cmp ref.err mix.err; then
        echo "FAIL: $label (gcc=$ref_status mixed=$mix_status want=$want)" >&2
        exit 1
    fi
    echo "ok: $label"
}

echo "busybox tests (mixed build)"

check basename 0 /dev/null basename /usr/local/bin/foo
check cat 0 /dev/null cat fields
check cut 0 /dev/null cut -d ' ' -f 2 fields
check dirname 0 /dev/null dirname /tmp/foo
check echo 0 /dev/null echo hello world
check head 0 /dev/null head -n 1 fields
check sort 0 /dev/null sort lines
check sort-n 0 /dev/null sort -n lines
check tail 0 /dev/null tail -n 1 fields
check tr 0 tr-input tr a-z A-Z
check uniq 0 lines uniq
check wc 0 fields wc -l
check cmp 0 /dev/null cmp one one
check cmp-diff 1 /dev/null cmp one two
check grep 0 /dev/null grep foo match
check grep-miss 1 /dev/null grep nomatch match
