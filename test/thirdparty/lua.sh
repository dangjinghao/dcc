#!/bin/bash
repo='https://github.com/lua/lua.git'

SCRIPT_DIR="$(dirname "$(realpath "$0")")"
. "$SCRIPT_DIR/common"

git_checkout v5.5.0

echo "Treating only stat == -1 as system/pclose error"

git apply << 'EOF'
diff --git a/lauxlib.c b/lauxlib.c
--- a/lauxlib.c
+++ b/lauxlib.c
@@ -291,5 +291,5 @@
 LUALIB_API int luaL_execresult (lua_State *L, int stat) {
-  if (stat != 0 && errno != 0)  /* error with an 'errno'? */
+  if (stat == -1)  /* error with an 'errno'? */
     return luaL_fileresult(L, 0, NULL);
   else {
     const char *what = "exit";  /* type of termination */
EOF

echo "Propagating make errors and BUG status from the all wrapper"

git apply << 'EOF'
diff --git a/all b/all
--- a/all
+++ b/all
@@ -1,9 +1,11 @@
+set -e
 make -s -j
 cd testes/libs; make -s
 cd ..     # back to directory 'testes'
 ulimit -S -s 1100
 if { ../lua -W all.lua; } then
   echo -e "\n\n    final OK!!!!\n\n"
 else
   echo -e "\n\n    >>>> BUG!!!!\n\n"
+  exit 1
 fi
EOF

$rm testes/libs/*.so
$make clean
$make CC=$dcc TESTS='-DHARDSTACKTESTS -DLUA_USER_H=\"ltests.h\"'
$make -C testes/libs/ CC=$dcc TESTS='-DHARDSTACKTESTS -DLUA_USER_H=\"ltests.h\"'
: | PATH=$(pwd):$PATH ./all
