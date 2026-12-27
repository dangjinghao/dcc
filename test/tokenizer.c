#include "dcc.h"
#include <stdlib.h>
#include <string.h>

static void check(bool ok, const char *msg) {
  if (!ok) {
    fprintf(stderr, "lexer test: %s\n", msg);
    exit(1);
  }
}

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "usage: %s <lexer-input>\n", argv[0]);
    return 1;
  }

  Token *tok = tokenize_file(argv[1]);
  check(tok, "tokenize_file failed");

  check(tok[0].kind == TK_SHR_ASSIGN, ">>=");
  check(tok[1].kind == TK_SHR, ">>");
  check(tok[2].kind == TK_GT, ">");
  check(tok[3].kind == TK_ELLIPSIS, "...");
  check(tok[4].kind == TK_IF, "if");
  check(tok[5].kind == TK_IDENT, "ifx");
  check(tok[6].kind == TK_STR && tok[6].ty && tok[6].ty->size == 5 &&
            tok[6].str && memcmp(tok[6].str, "abcd", 5) == 0,
        "narrow string");
  check(tok[7].kind == TK_SEMICOLON, ";");

  int mixed[] = {'h', 'i', 'y', 'o', 0};
  check(tok[8].kind == TK_STR && tok[8].ty &&
            tok[8].ty->size == (int)sizeof(mixed) && tok[8].str &&
            memcmp(tok[8].str, mixed, sizeof(mixed)) == 0,
        "mixed string");
  check(tok[8].line_no == 4, "mixed string line");
  check(tok[9].kind == TK_IDENT && tok[9].line_no == 5 &&
            tok[9].filename && strcmp(tok[9].filename, argv[1]) == 0,
        "before marker");
  check(tok[10].kind == TK_IDENT && tok[10].line_no == 77 &&
            tok[10].filename && strcmp(tok[10].filename, "marker.c") == 0,
        "after marker");
  check(tok[11].kind == TK_EOF, "EOF");
  return 0;
}
