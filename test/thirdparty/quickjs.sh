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
@@ -44679,6 +44681,9 @@
     return JS_NewBool(ctx, is_safe_integer(d));
 }

+/* NaN/infinity as IEEE binary64 bits (dcc rejects division by zero). */
+#define JS_DBL_BITS(name, bits) { name, 0, JS_DEF_PROP_DOUBLE, 0, .u = { .i64 = bits } }
+
 static const JSCFunctionListEntry js_number_funcs[] = {
     /* global ParseInt and parseFloat should be defined already or delayed */
     JS_ALIAS_BASE_DEF("parseInt", "parseInt", 0 ),
@@ -44689,9 +44694,9 @@
     JS_CFUNC_DEF("isSafeInteger", 1, js_number_isSafeInteger ),
     JS_PROP_DOUBLE_DEF("MAX_VALUE", 1.7976931348623157e+308, 0 ),
     JS_PROP_DOUBLE_DEF("MIN_VALUE", 5e-324, 0 ),
-    JS_PROP_DOUBLE_DEF("NaN", NAN, 0 ),
-    JS_PROP_DOUBLE_DEF("NEGATIVE_INFINITY", -INFINITY, 0 ),
-    JS_PROP_DOUBLE_DEF("POSITIVE_INFINITY", INFINITY, 0 ),
+    JS_DBL_BITS("NaN", 0x7ff8000000000000ULL),
+    JS_DBL_BITS("NEGATIVE_INFINITY", 0xfff0000000000000ULL),
+    JS_DBL_BITS("POSITIVE_INFINITY", 0x7ff0000000000000ULL),
     JS_PROP_DOUBLE_DEF("EPSILON", 2.220446049250313e-16, 0 ), /* ES6 */
     JS_PROP_DOUBLE_DEF("MAX_SAFE_INTEGER", 9007199254740991.0, 0 ), /* ES6 */
     JS_PROP_DOUBLE_DEF("MIN_SAFE_INTEGER", -9007199254740991.0, 0 ), /* ES6 */
@@ -54776,8 +54781,8 @@
     JS_CFUNC_MAGIC_DEF("encodeURIComponent", 1, js_global_encodeURI, 1 ),
     JS_CFUNC_DEF("escape", 1, js_global_escape ),
     JS_CFUNC_DEF("unescape", 1, js_global_unescape ),
-    JS_PROP_DOUBLE_DEF("Infinity", 1.0 / 0.0, 0 ),
-    JS_PROP_DOUBLE_DEF("NaN", NAN, 0 ),
+    JS_DBL_BITS("Infinity", 0x7ff0000000000000ULL),
+    JS_DBL_BITS("NaN", 0x7ff8000000000000ULL),
     JS_PROP_UNDEFINED_DEF("undefined", 0 ),
     JS_PROP_STRING_DEF("[Symbol.toStringTag]", "global", JS_PROP_CONFIGURABLE ),
     JS_CFUNC_DEF("eval", 1, js_global_eval ),
@@ -60597,7 +60602,9 @@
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
