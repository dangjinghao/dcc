#!/bin/bash
repo='https://github.com/bellard/quickjs.git'

SCRIPT_DIR="$(dirname "$(realpath "$0")")"
. "$SCRIPT_DIR/common"

git_checkout 3d5e064e9dd67c70f7962836505a7fa067bf0a4e

git apply << 'EOF'
diff --git a/quickjs.c b/quickjs.c
--- a/quickjs.c
+++ b/quickjs.c
@@ -60597,7 +60597,9 @@
 #elif defined(__x86_64) || defined(__i386__)
 static inline void cpu_pause(void)
 {
-    asm volatile("pause" ::: "memory");
+    atomic_signal_fence(memory_order_seq_cst);
+    asm volatile("pause");
+    atomic_signal_fence(memory_order_seq_cst);
 }
 #else
 static inline void cpu_pause(void)
EOF

$make clean
$make CC="$dcc" HOST_CC="$dcc" CONFIG_LTO= LDEXPORT=-Wl,--export-dynamic test
