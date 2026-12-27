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
    check(a->kind == b->kind, "global object kinds differ between parses");
    check(a->kind != OBJ_LOCAL, "local object in global list");
    if (a->kind == OBJ_FUNCTION) {
      // Prototypes have fn == NULL; both parses must agree.
      check((a->fn != NULL) == (b->fn != NULL),
            "function definition data differs between parses");
    }
    if (strncmp(a->name, ".L..", 4) == 0)
      saw_anon = true;
    a = a->next;
    b = b->next;
  }
  check(!a && !b, "global object list lengths differ");
  check(saw_anon, "expected anonymous global object names");

  Obj *g = NULL;
  Obj *comma = NULL;
  for (Obj *o = tu1.globals; o; o = o->next) {
    if (o->name && strcmp(o->name, "g") == 0)
      g = o;
    if (o->name && strcmp(o->name, "comma") == 0)
      comma = o;
  }
  check(g && g->kind == OBJ_FUNCTION, "missing function g");
  check(g->fn, "missing function definition data for g");
  check(g->fn->body, "g missing function body");
  check(g->fn->param_count == 1, "g parameter count mismatch");
  check(g->fn->locals.len > g->fn->param_count, "g missing local variables");
  check(g->fn->locals.data[0]->kind == OBJ_LOCAL, "g parameter kind mismatch");
  check(strcmp(g->fn->locals.data[0]->name, "n") == 0,
        "g parameter declaration order mismatch");

  const char *expected_locals[] = {"arr", "s", "vla"};
  int next_local = 0;
  for (int i = g->fn->param_count; i < g->fn->locals.len; i++) {
    Obj *local = g->fn->locals.data[i];
    check(local->kind == OBJ_LOCAL, "g local kind mismatch");
    const char *name = local->name;
    if (!name || !name[0])
      continue;
    check(next_local < 3 && strcmp(name, expected_locals[next_local]) == 0,
          "g local declaration order mismatch");
    next_local++;
  }
  check(next_local == 3, "g local variables missing");

  check(comma && comma->kind == OBJ_FUNCTION, "missing function comma");
  check(comma->fn, "missing function definition data for comma");
  check(comma->fn->body, "comma missing function body");
  Node *stmt = comma->fn->body->body;
  check(stmt, "comma missing first statement");
  check(stmt->kind == ND_EXPR_STMT, "comma first statement kind mismatch");
  check(stmt->lhs, "comma missing expression");
  check(stmt->lhs->kind == ND_COMMA, "comma expression kind mismatch");
  check(stmt->lhs->lhs && stmt->lhs->rhs, "comma expression missing operands");
  check(stmt->lhs->lhs->kind == ND_COMMA,
        "comma expression not left associative");
  check(stmt->lhs->rhs->kind == ND_VAR,
        "comma expression right operand kind mismatch");
  return 0;
}
