#!/bin/bash
repo='https://github.com/python/cpython.git'

SCRIPT_DIR="$(dirname "$(realpath "$0")")"
. "$SCRIPT_DIR/common"

git_checkout c75330605d4795850ec74fdc4d69aa5d92f76c00

git apply <<'PATCH'
diff --git a/Modules/selectmodule.c b/Modules/selectmodule.c
--- a/Modules/selectmodule.c
+++ b/Modules/selectmodule.c
@@ -1248,3 +1248,7 @@
 #ifdef HAVE_SYS_EPOLL_H
+// Some glibc headers erase packed even when __TINYC__ is defined.
+#pragma push_macro("__attribute__")
+#undef __attribute__
 #include <sys/epoll.h>
+#pragma pop_macro("__attribute__")
 #endif
diff --git a/Tools/peg_generator/pegen/build.py b/Tools/peg_generator/pegen/build.py
--- a/Tools/peg_generator/pegen/build.py
+++ b/Tools/peg_generator/pegen/build.py
@@ -56,6 +56,8 @@
     source_file_path = pathlib.Path(generated_source_path)
     extension_name = source_file_path.stem
     extra_compile_args = get_extra_flags("CFLAGS", "PY_CFLAGS_NODIST")
     extra_link_args = get_extra_flags("LDFLAGS", "PY_LDFLAGS_NODIST")
+    # Bind the generated parser locally instead of calling the interpreter parser.
+    extra_link_args.append("-Wl,-Bsymbolic-functions")
     if keep_asserts:
         extra_compile_args.append("-UNDEBUG")
diff --git a/Lib/test/test_email/test_utils.py b/Lib/test/test_email/test_utils.py
--- a/Lib/test/test_email/test_utils.py
+++ b/Lib/test/test_email/test_utils.py
@@ -129,5 +129,10 @@
     @unittest.skipUnless(os.path.exists('/usr/share/zoneinfo') or
                          os.path.exists('/usr/lib/zoneinfo'),
                          "Can't find the Olson's TZ database")
-    @test.support.run_with_tz('Europe/Kiev')
+    @test.support.run_with_tz(
+        'Europe/Kyiv'
+        if (os.path.exists('/usr/share/zoneinfo/Europe/Kyiv') or
+            os.path.exists('/usr/lib/zoneinfo/Europe/Kyiv'))
+        else 'Europe/Kiev'
+    )
     def test_variable_tzname(self):
PATCH

# Use libmpdec without extended inline assembly.
export PYTHON_DECIMAL_WITH_MACHINE=ansi64
CC=$dcc ./configure --without-ensurepip

$make clean
$make
./python -c 'import _decimal, select'

# Keep the upstream resource defaults except for external network access.
$make test \
  TESTOPTS="-u all,-largefile,-audio,-gui,-network,-urlfetch \
  -x test_socket test_ssl test_httplib test_ftplib \
  test_poplib test_smtplib test_smtpnet test_urllib test_urllib2 \
  test_urllib2net test_urllib2_localnet test_urllibnet test_urllib_response \
  test_asynchat test_asyncore test_socketserver \
  test_telnetlib test_imaplib test_nntplib test_xmlrpc_net \
  test_http_cookiejar test_http_cookies test_httpservers \
  test_docxmlrpc test_robotparser test_timeout"
