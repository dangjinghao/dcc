#!/bin/bash
repo='https://github.com/git/git.git'

SCRIPT_DIR="$(dirname "$(realpath "$0")")"
. "$SCRIPT_DIR/common"

git_checkout v2.98.0

# t7900 expects hourly, daily, weekly. Bitwise OR does not sequence calls.
git apply <<'PATCH'
diff --git a/builtin/gc.c b/builtin/gc.c
--- a/builtin/gc.c
+++ b/builtin/gc.c
@@ -2832,9 +2832,10 @@
 static int systemd_timer_delete_units(void)
 {
-	int minute = get_random_minute();
-	/* Purposefully not short-circuited to make sure all are called. */
-	return systemd_timer_enable_unit(0, SCHEDULE_HOURLY, minute) |
-	       systemd_timer_enable_unit(0, SCHEDULE_DAILY, minute) |
-	       systemd_timer_enable_unit(0, SCHEDULE_WEEKLY, minute) |
-	       systemd_timer_delete_unit_files();
+	int minute = get_random_minute();
+	int ret;
+	/* Purposefully not short-circuited to make sure all are called. */
+	ret = systemd_timer_enable_unit(0, SCHEDULE_HOURLY, minute);
+	ret |= systemd_timer_enable_unit(0, SCHEDULE_DAILY, minute);
+	ret |= systemd_timer_enable_unit(0, SCHEDULE_WEEKLY, minute);
+	return ret | systemd_timer_delete_unit_files();
 }
PATCH

# Exercise the upstream C implementation without requiring Cargo.
export NO_RUST=1
$make clean
# Only the Clar test harness needs the host compiler until dcc's wchar_t
# agrees with the element type of wide string literals.
$make V=1 CC="$dcc" --eval='t/unit-tests/clar/clar.o: private override CC = gcc' test
