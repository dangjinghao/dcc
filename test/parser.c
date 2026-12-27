#include "dcc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check(bool ok, const char *msg) {
  if (!ok) {
    fprintf(stderr, "parser test: %s\n", msg);
    exit(1);
  }
}

static TranslationUnit parse_file(char *path) {
  TranslationUnit tu = {};
  tu.tokens = tokenize_file(path);
  check(tu.tokens.data, "tokenize_file failed");
  parse(&tu);
  check(tu.globals, "parse produced no globals");
  return tu;
}

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "usage: %s <parser-input>\n", argv[0]);
    return 1;
  }

  TranslationUnit tu1 = parse_file(argv[1]);
  TranslationUnit tu2 = parse_file(argv[1]);

  check(tu1.globals != tu2.globals, "translation units share globals");
  Obj *a = tu1.globals;
  Obj *b = tu2.globals;
  bool saw_anon = false;
  while (a && b) {
    check(a != b, "translation units share a global object");
    check(a->name && b->name, "global object missing name");
    check(strcmp(a->name, b->name) == 0,
          "global object names differ between parses");
    if (strncmp(a->name, ".L..", 4) == 0)
      saw_anon = true;
    a = a->next;
    b = b->next;
  }
  check(!a && !b, "global object list lengths differ");
  check(saw_anon, "expected anonymous global object names");
  return 0;
}
