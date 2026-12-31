#!/bin/bash
repo='https://github.com/c-testsuite/c-testsuite.git'

SCRIPT_DIR="$(dirname "$(realpath "$0")")"
. "$SCRIPT_DIR/common"

git_checkout 5c7275656d751de0e68b2d340a95b5681858ed07

echo "Propagating failed test cases to exit status"

git apply << 'EOF'
diff --git a/single-exec b/single-exec
--- a/single-exec
+++ b/single-exec
@@ -3,2 +3,3 @@
 set -e
+failed=0
 set -u
@@ -59,4 +60,5 @@
     if ! timeout 5m $runner $t > $scratchdir/t.out 2>&1
     then
         result="not ok"
+        failed=1
     fi
@@ -64,3 +65,5 @@
     echo "$result" "$t"
     sed -e 's/^/\#/' $scratchdir/t.out
 done
+
+exit $failed
EOF

CC="$dcc" CFLAGS=-lm ./single-exec posix
