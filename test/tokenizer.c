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

  TokenArray list = tokenize_file(argv[1]);
  check(list.data && list.len == 20 && list.cap >= list.len,
        "tokenize_file failed");
  Token *tok = list.data;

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
            type_size(tok[6].literal->ty) == 5 && tok[6].literal->str &&
            memcmp(tok[6].literal->str, "abcd", 5) == 0,
        "narrow string");
  check(tok[7].kind == TK_SEMICOLON && !tok[7].literal, ";");

  int mixed[] = {'h', 'i', 'y', 'o', 0};
  check(tok[8].kind == TK_STR && tok[8].literal && tok[8].literal->ty &&
            type_size(tok[8].literal->ty) == (int)sizeof(mixed) &&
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
  const char *idents[] = {"$foo_变量1", "变量_$2", "_x1$y"};
  for (int i = 0; i < 3; i++) {
    int len = (int)strlen(idents[i]);
    check(tok[13 + i].kind == TK_IDENT && tok[13 + i].len == len &&
              memcmp(tok[13 + i].loc, idents[i], len) == 0,
          "mixed ASCII/non-ASCII identifier");
    check_location(&tok[13 + i], "marker.c", 84, "mixed identifier location");
  }
  check(tok[16].kind == TK_NUM && tok[16].len == 3, "digit not identifier");
  check(tok[17].kind == TK_NUM && tok[17].literal &&
            tok[17].literal->ty &&
            type_size(tok[17].literal->ty) == (int)sizeof(int) &&
            (uint32_t)tok[17].literal->val == 0x80000000u,
        "wide char hex escape");
  uint32_t wide_str[] = {0xffffffffu, 0};
  check(tok[18].kind == TK_STR && tok[18].literal && tok[18].literal->ty &&
            type_size(tok[18].literal->ty) == (int)sizeof(wide_str) &&
            tok[18].literal->str &&
            memcmp(tok[18].literal->str, wide_str, sizeof(wide_str)) == 0,
        "wide string hex escape");
  check(tok[19].kind == TK_EOF && !tok[19].literal, "EOF");
  check_location(&tok[19], "marker.c", 86, "EOF location");

  // Tokens keep their source mapping after the same path is tokenized again.
  TokenArray list2 = tokenize_file(argv[1]);
  check(list2.data && list2.len == 20 && list2.cap >= list2.len,
        "second tokenize_file failed");
  Token *tok2 = list2.data;
  check(tok2[19].kind == TK_EOF && !tok2[19].literal, "second EOF");
  check(tok2[17].kind == TK_NUM && tok2[17].literal &&
            (uint32_t)tok2[17].literal->val == 0x80000000u,
        "second wide char hex escape");
  check(tok2[18].kind == TK_STR && tok2[18].literal &&
            tok2[18].literal->str &&
            memcmp(tok2[18].literal->str, wide_str, sizeof(wide_str)) == 0,
        "second wide string hex escape");
  check(tok2[6].kind == TK_STR && tok2[6].literal && tok2[6].literal->str &&
            memcmp(tok2[6].literal->str, "abcd", 5) == 0,
        "second narrow string");
  check_location(&tok[8], argv[1], 4, "old mapping after retokenize");
  check_location(&tok[10], "marker.c", 77, "old marker after retokenize");
  check_location(&tok2[10], "marker.c", 77, "new marker after retokenize");
  check_location(&tok2[12], "marker.c", 83, "new comment after retokenize");

  // Combining mark (U+0301) adds no width.
  check(utf8_display_width("e\xcc\x81", 3) == 1, "combining mark width");
  // Wide character (U+4E00) occupies two columns.
  check(utf8_display_width("\xe4\xb8\x80", 3) == 2, "wide character width");
  // Four-byte UTF-8 round trip (U+1F600).
  char utf8[5] = {};
  int n = utf8_encode(utf8, 0x1F600);
  char *end = NULL;
  check(n == 4 && utf8_decode(&end, utf8) == 0x1F600 && end == utf8 + 4,
        "4-byte UTF-8 round trip");
  return 0;
}
