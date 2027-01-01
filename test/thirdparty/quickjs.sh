#!/bin/bash
repo='https://github.com/bellard/quickjs.git'

SCRIPT_DIR="$(dirname "$(realpath "$0")")"
. "$SCRIPT_DIR/common"

git_checkout 3d5e064e9dd67c70f7962836505a7fa067bf0a4e

git apply << 'EOF'
diff --git a/cutils.h b/cutils.h
--- a/cutils.h
+++ b/cutils.h
@@ -28,6 +28,7 @@
 #include <stdlib.h>
 #include <string.h>
 #include <inttypes.h>
+#include <stdbit.h>

 #define likely(x)       __builtin_expect(!!(x), 1)
 #define unlikely(x)     __builtin_expect(!!(x), 0)
@@ -125,28 +126,28 @@
         return b;
 }

-/* WARNING: undefined if a = 0 */
+/* Return 32 if a is 0. */
 static inline int clz32(unsigned int a)
 {
-    return __builtin_clz(a);
+    return stdc_leading_zeros_ui(a);
 }

-/* WARNING: undefined if a = 0 */
+/* Return 64 if a is 0. */
 static inline int clz64(uint64_t a)
 {
-    return __builtin_clzll(a);
+    return stdc_leading_zeros_ull(a);
 }

-/* WARNING: undefined if a = 0 */
+/* Return 32 if a is 0. */
 static inline int ctz32(unsigned int a)
 {
-    return __builtin_ctz(a);
+    return stdc_trailing_zeros_ui(a);
 }

-/* WARNING: undefined if a = 0 */
+/* Return 64 if a is 0. */
 static inline int ctz64(uint64_t a)
 {
-    return __builtin_ctzll(a);
+    return stdc_trailing_zeros_ull(a);
 }

 struct __attribute__((packed)) packed_u64 {
diff --git a/quickjs.c b/quickjs.c
--- a/quickjs.c
+++ b/quickjs.c
@@ -2053,7 +2053,9 @@
 /* Note: OS and CPU dependent */
 static inline uintptr_t js_get_stack_pointer(void)
 {
-    return (uintptr_t)__builtin_frame_address(0);
+    int local;
+
+    return (uintptr_t)&local;
 }

 static inline BOOL js_check_stack_overflow(JSRuntime *rt, size_t alloca_size)
@@ -22097,8 +22099,8 @@
     }
 }

-static void __attribute((unused)) dump_token(JSParseState *s,
-                                             const JSToken *token)
+static void dump_token(JSParseState *s,
+                       const JSToken *token)
 {
     switch(token->val) {
     case TOK_NUMBER:
@@ -60597,7 +60599,9 @@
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
