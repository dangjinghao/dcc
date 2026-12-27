#include "dcc.h"
#include <stdlib.h>
#include <string.h>

static void check(bool ok, const char *msg) {
  if (!ok) {
    fprintf(stderr, "lexer test: %s\n", msg);
    exit(1);
  }
}

static void check_location(Token *tok, const char *filename, int line,
                           const char *msg) {
  char *name = NULL;
  int name_len = 0;
  int line_no = 0;
  check(get_source_loc(tok->loc, &name, &name_len, &line_no),
        "location lookup failed");
  check(line_no == line && name_len == (int)strlen(filename) &&
            memcmp(name, filename, name_len) == 0,
        msg);
}

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "usage: %s <lexer-input>\n", argv[0]);
    return 1;
  }

  Token *tok = tokenize_file(argv[1]);
  check(tok, "tokenize_file failed");

#if defined(__x86_64__)
  check(sizeof(Token) == 24, "Token must be 24 bytes on x86_64");
#endif
  check(tok[0].kind == TK_SHR_ASSIGN && !tok[0].literal, ">>=");
  check(tok[1].kind == TK_SHR && !tok[1].literal, ">>");
  check(tok[2].kind == TK_GT && !tok[2].literal, ">");
  check(tok[3].kind == TK_ELLIPSIS && !tok[3].literal, "...");
  check(tok[4].kind == TK_IF && !tok[4].literal, "if");
  check(tok[5].kind == TK_IDENT && !tok[5].literal, "ifx");
  check(tok[6].kind == TK_STR && tok[6].literal && tok[6].literal->ty &&
            tok[6].literal->ty->size == 5 && tok[6].literal->str &&
            memcmp(tok[6].literal->str, "abcd", 5) == 0,
        "narrow string");
  check(tok[7].kind == TK_SEMICOLON && !tok[7].literal, ";");

  int mixed[] = {'h', 'i', 'y', 'o', 0};
  check(tok[8].kind == TK_STR && tok[8].literal && tok[8].literal->ty &&
            tok[8].literal->ty->size == (int)sizeof(mixed) &&
            tok[8].literal->str &&
            memcmp(tok[8].literal->str, mixed, sizeof(mixed)) == 0,
        "mixed string");
  check_location(&tok[8], argv[1], 4, "mixed string line");
  check(tok[9].kind == TK_IDENT && !tok[9].literal, "before marker");
  check_location(&tok[9], argv[1], 5, "before marker location");
  check(tok[10].kind == TK_IDENT && !tok[10].literal, "after marker");
  check_location(&tok[10], "marker.c", 77, "after marker location");
  check(tok[11].kind == TK_IDENT && !tok[11].literal, "after blank");
  check_location(&tok[11], "marker.c", 79, "blank line location");
  check(tok[12].kind == TK_IDENT && !tok[12].literal, "after comment");
  check_location(&tok[12], "marker.c", 83, "after comment location");
  check(tok[13].kind == TK_EOF && !tok[13].literal, "EOF");
  check_location(&tok[13], "marker.c", 84, "EOF location");

  // Tokens keep their source mapping after the same path is tokenized again.
  Token *tok2 = tokenize_file(argv[1]);
  check(tok2, "second tokenize_file failed");
  check(tok2[6].kind == TK_STR && tok2[6].literal && tok2[6].literal->str &&
            memcmp(tok2[6].literal->str, "abcd", 5) == 0,
        "second narrow string");
  check_location(&tok[8], argv[1], 4, "old mapping after retokenize");
  check_location(&tok[10], "marker.c", 77, "old marker after retokenize");
  check_location(&tok2[10], "marker.c", 77, "new marker after retokenize");
  check_location(&tok2[12], "marker.c", 83, "new comment after retokenize");
  return 0;
}
