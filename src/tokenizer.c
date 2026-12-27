#include "dcc.h"
#include <assert.h>
#include <ctype.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// Every tokenized buffer stays alive and registered with an eager line index
// so token loc pointers can be mapped to their filename and line.
typedef struct {
  char *start;
  char *filename;
  int filename_len;
  int line_no;
} LineInfo;

ARRAY_DEFINE(LineInfoArray, LineInfo, line_info_push, 64)

typedef struct DFile {
  char *name;
  char *contents;
  char *end;
  LineInfoArray lines;
  struct DFile *next;
} DFile;

static DFile *files;

ARRAY_DEFINE(TokenArray, Token, token_array_push, 256)

// Append a zero-initialized token to the contiguous token array.
static Token *push_token(TokenArray *tokens, TokenKind kind, char *start,
                         char *end) {
  Token tok = {};
  tok.kind = kind;
  tok.loc = start;
  tok.len = end - start;
  if (kind == TK_NUM || kind == TK_STR) {
    tok.literal = calloc(1, sizeof(Literal));
    if (!tok.literal)
      error("out of memory");
  }
  return token_array_push(tokens, tok);
}

static struct {
  TokenKind kind;
  char *spelling;
} token_map[] = {
#define XMACRO(kw, str) {kw, str},
#define PMACRO(punct, str) {punct, str},
#include "tokens.h"
#undef XMACRO
#undef PMACRO
    {TK__ALIGNOF, "__alignof__"},
    {TK__ALIGNOF, "__alignof"},
    {TK_CONST, "__const"},
    {TK_CONST, "__const__"},
    {TK_SIGNED, "__signed__"},
    {TK_SIGNED, "__signed"},
    {TK_TYPEOF, "__typeof__"},
    {TK_TYPEOF, "__typeof"},
    {TK_INLINE, "__inline__"},
    {TK_INLINE, "__inline"},
    {TK_VOLATILE, "__volatile__"},
    {TK_VOLATILE, "__volatile"},
    {TK__NORETURN, "__noreturn__"},
    {TK_ASM, "__asm"},
    {TK_ASM, "__asm__"},
    {TK_RESTRICT, "__restrict"},
    {TK_RESTRICT, "__restrict__"},
    {TK_THREAD_LOCAL, "__thread"},
    {TK___ATTRIBUTE__, "__attribute"},
    {TK_EOF, "<EOF>"},
    {TK_IDENT, "<IDENT>"},
    {TK_STR, "<STR>"},
    {TK_NUM, "<NUM>"},
};

static const struct {
  TokenKind kind;
  char *spelling;
} punct_table[] = {
#define XMACRO(kw, str)
#define PMACRO(punct, str) {punct, str},
#include "tokens.h"
#undef XMACRO
#undef PMACRO
};

static TokenKind read_punct(char *p, int *len) {
  TokenKind kind = TK_EOF;
  int best = 0;
  for (size_t i = 0; i < sizeof(punct_table) / sizeof(*punct_table); i++) {
    int n = strlen(punct_table[i].spelling);
    if (n > best && str_startswith(p, punct_table[i].spelling)) {
      best = n;
      kind = punct_table[i].kind;
    }
  }
  *len = best;
  return kind;
}

static DFile *find_file(char *loc) {
  uintptr_t addr = (uintptr_t)loc;
  for (DFile *file = files; file; file = file->next) {
    // Include the trailing NUL so TK_EOF loc, which points at it, maps here.
    if ((uintptr_t)file->contents <= addr && addr <= (uintptr_t)file->end)
      return file;
  }
  return NULL;
}

// Append the current line metadata and advance the local line number.
static void record_line(DFile *file, LineInfo *line, char *start) {
  LineInfo recorded = *line;
  recorded.start = start;
  line_info_push(&file->lines, recorded);
  line->line_no++;
}

static LineInfo *find_line(DFile *file, char *loc) {
  // Binary search for the last line whose start is <= loc.
  int lo = 0;
  int hi = file->lines.len;
  while (lo < hi) {
    int mid = lo + (hi - lo) / 2;
    if (file->lines.data[mid].start <= loc)
      lo = mid + 1;
    else
      hi = mid;
  }
  return &file->lines.data[lo ? lo - 1 : 0];
}

bool get_source_loc(char *loc, char **filename, int *filename_len,
                    int *line_no) {
  DFile *file = find_file(loc);
  if (!file)
    return false;
  LineInfo *line = find_line(file, loc);
  *filename = line->filename;
  *filename_len = line->filename_len;
  *line_no = line->line_no;
  return true;
}

// Throw an error message with this format:
// <filename>:<line>: a = b + c;
//                    ^ <error message>
static void verror_at(LineInfo *info, char *loc, char *fmt, va_list ap) {
  char *line = info->start;
  char *end = loc;
  while (*end && *end != '\n') {
    end += 1;
  }
  int indent = fprintf(stderr, "%.*s:%d: ", info->filename_len,
                       info->filename, info->line_no);
  fprintf(stderr, "%.*s\n", (int)(end - line), line);

  int pos = utf8_display_width(line, loc - line) + indent;

  fprintf(stderr, "%*s^ ", pos, "");
  vfprintf(stderr, fmt, ap);
  fprintf(stderr, "\n");
}

static void verror_loc(char *loc, char *fmt, va_list ap) {
  DFile *file = find_file(loc);
  if (!file) {
    fprintf(stderr, "dcc: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    return;
  }

  LineInfo *line = find_line(file, loc);
  verror_at(line, loc, fmt, ap);
}

void error_at(char *loc, char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  verror_loc(loc, fmt, ap);
  va_end(ap);
  exit(1);
}

void error_tok(Token *tok, char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  verror_loc(tok->loc, fmt, ap);
  va_end(ap);
  exit(1);
}

void warn_tok(Token *tok, char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  verror_loc(tok->loc, fmt, ap);
  va_end(ap);
}

bool equal(Token *tok, char *op) {
  return strlen(op) == tok->len && memcmp(tok->loc, op, tok->len) == 0;
}

static bool is_ident1_ascii(unsigned char c) {
  return ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z') || c == '_' ||
         c == '$';
}

static bool is_ident2_ascii(unsigned char c) {
  return is_ident1_ascii(c) || ('0' <= c && c <= '9');
}

static int read_ident(char *start) {
  char *p = start;
  if ((unsigned char)*p < 0x80) {
    if (!is_ident1_ascii((unsigned char)*p))
      return 0;
    p++;
  } else {
    uint32_t c = utf8_decode(&p, p);
    if (!is_ident1(c))
      return 0;
  }

  while (true) {
    if ((unsigned char)*p < 0x80) {
      if (!is_ident2_ascii((unsigned char)*p))
        return p - start;
      p++;
    } else {
      char *q = NULL;
      uint32_t c = utf8_decode(&q, p);
      if (!is_ident2(c))
        return p - start;
      p = q;
    }
  }
}

static int from_hex(char c) {
  if ('0' <= c && c <= '9')
    return c - '0';
  if ('a' <= c && c <= 'f')
    return c - 'a' + 10;
  return c - 'A' + 10;
}

#define isodigit(c) ('0' <= (c) && (c) <= '7')

// Read the escaped char after `\`
// e.g. \56
//       ^
// e.g. \x56
//       ^
static int read_escaped_char(char *p, char **new_pos) {

  if (isodigit(*p)) {
    // Read an octal number.
    int c = *p++ - '0';
    if (isodigit(*p)) {
      c = (c << 3) + (*p++ - '0');
      if (isodigit(*p))
        c = (c << 3) + (*p++ - '0');
    }
    *new_pos = p;
    return c;
  }

  if (*p == 'x') {
    // Read a hexadecimal number.
    p++;
    if (!isxdigit(*p))
      error_at(p, "invalid hex escape sequence");

    int c = 0;
    for (; isxdigit(*p); p++)
      c = (c << 4) + from_hex(*p);
    *new_pos = p;
    return c;
  }

  *new_pos = p + 1;
  switch (*p) {
  case 'a':
    return '\a';
  case 'b':
    return '\b';
  case 't':
    return '\t';
  case 'n':
    return '\n';
  case 'v':
    return '\v';
  case 'f':
    return '\f';
  case 'r':
    return '\r';
  // [GNU] \e for the ASCII escape character is a GNU C extension.
  case 'e':
    return '\e';
  default:
    return *p;
  }
}

// Find a closing double-quote.
static char *string_literal_end(char *p) {
  char *start = p;
  for (; *p != '"'; p++) {
    if (*p == '\n' || *p == '\0')
      error_at(start, "unclosed string literal");
    if (*p == '\\') {
      p++; // skip '\\'
      // avoid stop at '\"'
    }
  }
  return p;
}

// Decode a string literal body into the byte width of `basety`.
static char *decode_string_literal(char *quote, char *end, Type *basety,
                                   int *out_len) {
  int len = 0;

  if (basety->size == 1) {
    char *buf = calloc(end - quote + 1, sizeof(char));
    for (char *p = quote + 1; p < end;) {
      if (*p == '\\')
        buf[len++] = read_escaped_char(p + 1, &p);
      else
        buf[len++] = *p++;
    }
    *out_len = len;
    return buf;
  }

  if (basety->size == 2) {
    uint16_t *buf = calloc(end - quote + 1, sizeof(uint16_t));
    for (char *p = quote + 1; p < end;) {
      if (*p == '\\') {
        buf[len++] = read_escaped_char(p + 1, &p);
        continue;
      }

      uint32_t c = utf8_decode(&p, p);
      if (c < 0x10000) {
        buf[len++] = c;
      } else {
        c -= 0x10000;
        buf[len++] = 0xd800 + ((c >> 10) & 0x3ff);
        buf[len++] = 0xdc00 + (c & 0x3ff);
      }
    }
    *out_len = len;
    return (char *)buf;
  }

  uint32_t *buf = calloc(end - quote + 1, sizeof(uint32_t));
  for (char *p = quote + 1; p < end;) {
    if (*p == '\\')
      buf[len++] = read_escaped_char(p + 1, &p);
    else
      buf[len++] = utf8_decode(&p, p);
  }
  *out_len = len;
  return (char *)buf;
}

static Token *read_string_literal(TokenArray *tokens, char *start, char *quote,
                                  Type *basety) {
  char *end = string_literal_end(quote + 1);
  int len;
  char *buf = decode_string_literal(quote, end, basety, &len);

  Token *tok = push_token(tokens, TK_STR, start, end + 1);
  tok->literal->ty = array_of(basety, len + 1);
  tok->literal->str = buf;
  return tok;
}

static Token *read_char_literal(TokenArray *tokens, char *start, char *quote,
                                Type *ty) {
  char *p = quote + 1;
  if (*p == '\0')
    error_at(start, "unclosed char literal");

  int c;
  if (*p == '\\')
    c = read_escaped_char(p + 1, &p);
  else
    c = utf8_decode(&p, p);

  char *end = strchr(p, '\'');
  if (!end)
    error_at(p, "unclosed char literal");

  Token *tok = push_token(tokens, TK_NUM, start, end + 1);
  tok->literal->val = c;
  tok->literal->ty = ty;
  return tok;
}

static uint32_t read_universal_char(char *p, int len) {
  uint32_t c = 0;
  for (int i = 0; i < len; i++) {
    if (!isxdigit(p[i]))
      return 0;
    c = (c << 4) | from_hex(p[i]);
  }
  return c;
}
// Replace \u or \U escape sequences with corresponding UTF-8 bytes.
static void convert_universal_chars(char *p) {
  char *q = p;

  while (*p) {
    if (str_startswith(p, "\\u")) {
      uint32_t c = read_universal_char(p + 2, 4);
      if (c) {
        p += 6;
        q += utf8_encode(q, c);
      } else {
        *q++ = *p++;
      }
    } else if (str_startswith(p, "\\U")) {
      uint32_t c = read_universal_char(p + 2, 8);
      if (c) {
        p += 10;
        q += utf8_encode(q, c);
      } else {
        *q++ = *p++;
      }
    } else if (p[0] == '\\') {
      *q++ = *p++;
      *q++ = *p++;
    } else {
      *q++ = *p++;
    }
  }

  *q = '\0';
}

static bool convert_number_integer_type(Token *tok) {
  char *p = tok->loc;
  // Read a binary, octal, decimal or hexadecimal number.
  int base = 10;
  if (!strncasecmp(p, "0x", 2) && isxdigit(p[2])) {
    p += 2;
    base = 16;
  } else if (!strncasecmp(p, "0b", 2) && (p[2] == '0' || p[2] == '1')) {
    p += 2;
    base = 2;
  } else if (*p == '0') {
    base = 8;
  }

  uint64_t val = strtoul(p, &p, base);

  // Read U, L or LL suffixes.
  bool l = false;
  bool u = false;
  if (str_startswith(p, "LLU") || str_startswith(p, "LLu") ||
      str_startswith(p, "llU") || str_startswith(p, "llu") ||
      str_startswith(p, "ULL") || str_startswith(p, "Ull") ||
      str_startswith(p, "uLL") || str_startswith(p, "ull")) {
    p += 3;
    l = u = true;
  } else if (str_startswithcase(p, "lu") || str_startswithcase(p, "ul")) {
    p += 2;
    l = u = true;
  } else if (str_startswith(p, "LL") || str_startswith(p, "ll")) {
    p += 2;
    l = true;
  } else if (str_startswithcase(p, "l")) {
    p++;
    l = true;
  } else if (str_startswithcase(p, "u")) {
    p++;
    u = true;
  }

  if (p != tok->loc + tok->len) {
    return false;
  }

  // in fact we will reuse the basic type which declared in type.c
  // so we don't worry about this stack pointer.
  Type *ty;
  if (base == 10) {
    if (l && u)
      ty = ty_ulong;
    else if (l)
      ty = ty_long;
    else if (u)
      ty = (val >> 32) ? ty_ulong : ty_uint;
    else
      ty = (val >> 31) ? ty_long : ty_int;
  } else {
    if (l && u)
      ty = ty_ulong;
    else if (l)
      ty = (val >> 63) ? ty_ulong : ty_long;
    else if (u)
      ty = (val >> 32) ? ty_ulong : ty_uint;
    else if (val >> 63)
      ty = ty_ulong;
    else if (val >> 32)
      ty = ty_long;
    else if (val >> 31)
      ty = ty_uint;
    else
      ty = ty_int;
  }
  tok->literal->val = val;
  tok->literal->ty = ty;
  return tok;
}

// convert a number token to integer number token or fp number token
static void convert_number(Token *tok) {
  assert(tok->kind == TK_NUM);
  if (convert_number_integer_type(tok)) {
    return;
  }

  // not an integer, should be fp.
  char *end;
  long double val = strtold(tok->loc, &end);
  Type *ty;
  if (*end == 'f' || *end == 'F') {
    ty = ty_float;
    end++;
  } else if (*end == 'l' || *end == 'L') {
    ty = ty_ldouble;
    end++;
  } else {
    ty = ty_double;
  }
  if (tok->loc + tok->len != end) {
    error_tok(tok, "invalid numeric constant");
  }
  tok->literal->fval = val;
  tok->literal->ty = ty;
}

// Returns the contents of a given file.
static char *read_file(char *path) {
  FILE *fp;

  if (strcmp(path, "-") == 0) {
    // By convention, read from stdin if a given filename is "-".
    fp = stdin;
  } else {
    fp = fopen(path, "rb");
    if (!fp)
      return NULL;
  }

  char *buf;
  size_t buflen;
  FILE *out = open_memstream(&buf, &buflen);

  // Read the entire file.
  for (;;) {
    char buf2[4096];
    int n = fread(buf2, 1, sizeof(buf2), fp);
    if (n == 0)
      break;
    fwrite(buf2, 1, n, out);
  }

  if (fp != stdin)
    fclose(fp);

  // Make sure that the last line is properly terminated with '\n'.
  fflush(out);
  if (buflen == 0 || buf[buflen - 1] != '\n')
    fputc('\n', out);
  fputc('\0', out);
  fclose(out);
  return buf;
}

// Replaces \r or \r\n with \n.
static void canonicalize_newline(char *p) {
  int i = 0, j = 0;

  while (p[i]) {
    if (p[i] == '\r' && p[i + 1] == '\n') {
      i += 2;
      p[j++] = '\n';
    } else if (p[i] == '\r') {
      i++;
      p[j++] = '\n';
    } else {
      p[j++] = p[i++];
    }
  }

  p[j] = '\0';
}

// Removes backslashes followed by a newline.
static void remove_backslash_newline(char *p) {
  int i = 0, j = 0;

  // We want to keep the number of newline characters so that
  // the logical line number matches the physical one.
  // This counter maintain the number of newlines we have removed.
  int n = 0;

  while (p[i]) {
    if (p[i] == '\\' && p[i + 1] == '\n') {
      i += 2;
      n++;
    } else if (p[i] == '\n') {
      p[j++] = p[i++];
      for (; n > 0; n--)
        p[j++] = '\n';
    } else {
      p[j++] = p[i++];
    }
  }

  for (; n > 0; n--)
    p[j++] = '\n';
  p[j] = '\0';
}

void error(char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vfprintf(stderr, fmt, ap);
  fprintf(stderr, "\n");
  exit(1);
}

static char *token_to_str(TokenKind t) {
  for (int i = 0; i < sizeof(token_map) / sizeof(token_map[0]); i++) {
    if (t == token_map[i].kind)
      return token_map[i].spelling;
  }
  return NULL;
}

static TokenKind str_to_kw(char *s, size_t len) {
  for (int i = 0; i < sizeof(token_map) / sizeof(token_map[0]); i++) {
    if (strlen(token_map[i].spelling) == len &&
        !strncmp(token_map[i].spelling, s, len)) {
      return token_map[i].kind;
    }
  }
  return TK_EOF;
}

// Ensure that the current token has kind `tk`.
Token *skip(Token *tok, TokenKind tk) {
  if (tok->kind != tk) {
    error_tok(tok, "expected '%s'", token_to_str(tk));
  }
  return tok + 1;
}

bool consume(Token **rest, Token *tok, TokenKind tk) {
  if (tok->kind == tk) {
    *rest = tok + 1;
    return true;
  }
  *rest = tok;
  return false;
}

bool consume_str(Token **rest, Token *tok, char *str) {
  if (equal(tok, str)) {
    *rest = tok + 1;
    return true;
  }
  *rest = tok;
  return false;
}

static void convert_ident_to_keyword(Token *tok) {
  assert(tok->kind == TK_IDENT);
  TokenKind k = str_to_kw(tok->loc, tok->len);
  if (k != TK_EOF) {
    tok->kind = k;
  }
}

static TokenArray tokenize(DFile *file) {
  LineInfo line = {
      .filename = file->name,
      .filename_len = strlen(file->name),
      .line_no = 1,
  };
  record_line(file, &line, file->contents);

  char *p = file->contents;
  TokenArray tokens = {};
  bool at_bol = true;

  while (*p) {
    if (at_bol && *p == '#') {
      char *q = p + 1;
      while (*q && *q != '\n' && isspace((unsigned char)*q))
        q++;
      if (isdigit((unsigned char)*q)) {
        line.line_no = strtol(q, &q, 10);
        while (*q && *q != '\n' && isspace((unsigned char)*q))
          q++;
        if (*q == '"') {
          line.filename = q + 1;
          q++;
          while (*q && *q != '"' && *q != '\n')
            q++;
          line.filename_len = q - line.filename;
        }
      }
      while (*p && *p != '\n')
        p++;
      continue;
    }

    if (str_startswith(p, "//")) {
      p += 2;
      while (*p != '\n') // it's guaranteed to be \n or \0 eventually
        p++;
      continue;
    }

    if (str_startswith(p, "/*")) {
      char *q = strstr(p + 2, "*/");
      if (!q) {
        error_at(p, "unclosed block comment");
      }
      char *end = q + 2;
      for (char *r = p; r < end; r++) {
        if (*r == '\n') {
          at_bol = true;
          record_line(file, &line, r + 1);
        }
      }
      p = end;
      continue;
    }

    if (isspace(*p)) {
      if (*p == '\n') {
        at_bol = true;
        p++;
        record_line(file, &line, p);
      } else {
        p++;
      }
      continue;
    }

    at_bol = false;

    if (isdigit(*p) || (*p == '.' && isdigit(p[1]))) {
      char *start = p++;

      while (true) {
        if (p[0] && p[1] && strchr("eEpP", p[0]) && strchr("+-", p[1]))
          p += 2;
        else if (isalnum(*p) || *p == '.')
          p++;
        else
          break;
      }
      Token *tok = push_token(&tokens, TK_NUM, start, p);
      convert_number(tok);
      continue;
    }

    if (*p == '"') {
      Token *tok = read_string_literal(&tokens, p, p, ty_char);
      p += tok->len;
      continue;
    }

    // UTF-8 string literal
    if (str_startswith(p, "u8\"")) {
      Token *tok = read_string_literal(&tokens, p, p + 2, ty_char);
      p += tok->len;
      continue;
    }

    // UTF-16 string literal
    if (str_startswith(p, "u\"")) {
      Token *tok = read_string_literal(&tokens, p, p + 1, ty_ushort);
      p += tok->len;
      continue;
    }

    // Wide string literal
    if (str_startswith(p, "L\"")) {
      Token *tok = read_string_literal(&tokens, p, p + 1, ty_int);
      p += tok->len;
      continue;
    }

    // UTF-32 string literal
    if (str_startswith(p, "U\"")) {
      Token *tok = read_string_literal(&tokens, p, p + 1, ty_uint);
      p += tok->len;
      continue;
    }

    if (*p == '\'') {
      Token *tok = read_char_literal(&tokens, p, p, ty_int);
      tok->literal->val = (char)tok->literal->val;
      p += tok->len;
      continue;
    }

    // UTF-16 character literal
    if (str_startswith(p, "u'")) {
      Token *tok = read_char_literal(&tokens, p, p + 1, ty_ushort);
      tok->literal->val &= 0xffff;
      p += tok->len;
      continue;
    }

    // Wide character literal
    if (str_startswith(p, "L'")) {
      Token *tok = read_char_literal(&tokens, p, p + 1, ty_int);
      p += tok->len;
      continue;
    }

    // UTF-32 character literal
    if (str_startswith(p, "U'")) {
      Token *tok = read_char_literal(&tokens, p, p + 1, ty_uint);
      p += tok->len;
      continue;
    }

    int ident_len = read_ident(p);
    if (ident_len) {
      Token *tok = push_token(&tokens, TK_IDENT, p, p + ident_len);
      convert_ident_to_keyword(tok);
      p += tok->len;
      continue;
    }

    int punct_len;
    TokenKind punct_kind = read_punct(p, &punct_len);
    if (punct_len) {
      push_token(&tokens, punct_kind, p, p + punct_len);
      p += punct_len;
      continue;
    }

    error_at(p, "invalid token");
  }
  push_token(&tokens, TK_EOF, p, p);
  return tokens;
}

static DFile *new_file(char *name, char *contents) {
  DFile *file = calloc(1, sizeof(DFile));
  if (!file)
    error("out of memory");
  file->name = name;
  file->contents = contents;
  file->end = contents + strlen(contents);
  file->next = files;
  files = file;
  return file;
}

typedef enum {
  STR_NONE,
  STR_UTF8,
  STR_UTF16,
  STR_UTF32,
  STR_WIDE,
} StringKind;

static char *string_quote(Token *tok) {
  char *p = tok->loc;
  if (*p == '"')
    return p;
  if (p[0] == 'u' && p[1] == '8')
    return p + 2;
  return p + 1;
}

static StringKind getStringKind(Token *tok) {
  if (tok->len >= 2 && tok->loc[0] == 'u' && tok->loc[1] == '8')
    return STR_UTF8;

  switch (tok->loc[0]) {
  case '"':
    return STR_NONE;
  case 'u':
    return STR_UTF16;
  case 'U':
    return STR_UTF32;
  case 'L':
    return STR_WIDE;
  }
  unreachable();
}

static void reencode_string_literal(Token *tok, Type *basety) {
  char *quote = string_quote(tok);
  char *end = tok->loc + tok->len - 1;
  int len;
  char *buf = decode_string_literal(quote, end, basety, &len);
  free(tok->literal->str);
  tok->literal->str = buf;
  tok->literal->ty = array_of(basety, len + 1);
}

// Convert narrow literals in a string group to its widest type, then
// concatenate the group into its first token.
static void join_string_literal_group(Token *group, int count) {
  StringKind kind = STR_NONE;
  Type *basety = group[0].literal->ty->base;

  for (int i = 0; i < count; i++) {
    StringKind k = getStringKind(&group[i]);
    if (k == STR_NONE)
      continue;

    if (kind == STR_NONE) {
      kind = k;
      basety = group[i].literal->ty->base;
    } else if (kind != k) {
      error_tok(&group[i],
                "unsupported non-standard concatenation of string literals");
    }
  }

  if (basety->size > 1) {
    for (int i = 0; i < count; i++) {
      if (group[i].literal->ty->base->size == 1)
        reencode_string_literal(&group[i], basety);
    }
  }

  Type *base = group[0].literal->ty->base;
  int len = group[0].literal->ty->array_len;
  for (int i = 1; i < count; i++)
    len += group[i].literal->ty->array_len - 1;

  char *buf = calloc(len, base->size);
  int offset = 0;
  for (int i = 0; i < count; i++) {
    Token *tok = &group[i];
    memcpy(buf + offset, tok->literal->str, tok->literal->ty->size);
    offset += tok->literal->ty->size - base->size;
    free(tok->literal->str);
    if (i > 0)
      free(tok->literal);
  }

  group[0].literal->ty = array_of(base, len);
  group[0].literal->str = buf;
}

// Concatenate adjacent string literals in place, compacting the array.
static void join_adjacent_string_literals(TokenArray *tokens) {
  int write = 0;

  for (int read = 0; read < tokens->len;) {
    if (tokens->data[read].kind == TK_STR &&
        read + 1 < tokens->len &&
        tokens->data[read + 1].kind == TK_STR) {
      int end = read + 2;
      while (end < tokens->len && tokens->data[end].kind == TK_STR)
        end++;

      join_string_literal_group(&tokens->data[read], end - read);
      tokens->data[write++] = tokens->data[read];
      read = end;
    } else {
      tokens->data[write++] = tokens->data[read++];
    }
  }

  tokens->len = write;
}

Token *tokenize_file(char *path) {
  char *p = read_file(path);
  if (!p)
    return NULL;

  // UTF-8 texts may start with a 3-byte "BOM" marker sequence.
  // If exists, just skip them because they are useless bytes.
  // (It is actually not recommended to add BOM markers to UTF-8
  // texts, but it's not uncommon particularly on Windows.)
  if (!memcmp(p, "\xef\xbb\xbf", 3))
    p += 3;

  canonicalize_newline(p);
  remove_backslash_newline(p);
  convert_universal_chars(p);

  DFile *file = new_file(path, p);

  TokenArray tokens = tokenize(file);
  join_adjacent_string_literals(&tokens);

  Token *data = realloc(tokens.data, tokens.len * sizeof(Token));
  if (data)
    tokens.data = data;
  return tokens.data;
}