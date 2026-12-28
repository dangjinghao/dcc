#include "dcc.h"
#include <stdlib.h>

static CastKind classify_implicit_cast(Type *src, Type *dst) {
  Type *s = src ? unqualified_type(src) : NULL;
  Type *d = dst ? unqualified_type(dst) : NULL;
  if (!s || !d)
    return CAST_NOOP;

  if (is_same_type(s, d))
    return CAST_NOOP;
  if (d->kind == TY_VOID)
    return CAST_TO_VOID;
  if (s->kind == TY_PTR || d->kind == TY_PTR)
    return CAST_POINTER;
  if (is_flonum(s) || is_flonum(d))
    return CAST_FLOATING;
  if (is_integer(s) && is_integer(d))
    return CAST_INTEGRAL;
  return CAST_NOOP;
}

static Node *new_cast_impl(Node *expr, Type *ty, bool explicit) {
  add_type(expr, false);

  Node *node = calloc(1, sizeof(Node));
  node->kind = ND_CAST;
  node->tok = expr->tok;
  node->lhs = expr;
  node->ty = copy_type(ty);
  node->category = VC_RVALUE;
  node->cast_kind =
      explicit ? CAST_EXPLICIT : classify_implicit_cast(expr->ty, ty);
  return node;
}

// Implicit conversion inserted by semantic analysis.
Node *new_cast(Node *expr, Type *ty) { return new_cast_impl(expr, ty, false); }

// Explicit cast from `(type-name) expr` in the parser.
Node *new_explicit_cast(Node *expr, Type *ty) {
  return new_cast_impl(expr, ty, true);
}

ValueCategory sema_value_category(Node *node) {
  switch (node->kind) {
  case ND_VAR:
    if (node->var && node->var->ty &&
        unwrap_atomic(node->var->ty)->kind == TY_FUNC)
      return VC_FUNCTION;
    return VC_LVALUE;
  case ND_VLA_PTR:
    return VC_LVALUE;
  case ND_DEREF: {
    Type *base = node->lhs ? type_base(node->lhs->ty) : NULL;
    if (base && unwrap_atomic(base)->kind == TY_FUNC)
      return VC_FUNCTION;
    return VC_LVALUE;
  }
  case ND_MEMBER:
    if (node->lhs && node->lhs->category == VC_LVALUE)
      return VC_LVALUE;
    return VC_RVALUE;
  case ND_STMT_EXPR: {
    Node *stmt = node->body;
    if (!stmt)
      return VC_NONE;
    while (stmt->next)
      stmt = stmt->next;
    if (stmt->kind == ND_EXPR_STMT && stmt->lhs)
      return stmt->lhs->category;
    return VC_NONE;
  }
  case ND__SEQ:
    if (!node->_seq || node->_seq->len == 0)
      return VC_NONE;
    return node->_seq->data[node->_seq->len - 1]->category;
  case ND_NULL_EXPR:
  case ND_RETURN:
  case ND_IF:
  case ND_FOR:
  case ND_DO:
  case ND_SWITCH:
  case ND_CASE:
  case ND_BLOCK:
  case ND_GOTO:
  case ND_GOTO_EXPR:
  case ND_LABEL:
  case ND_EXPR_STMT:
  case ND_MEMZERO:
  case ND_ASM:
    return VC_NONE;
  default:
    return VC_RVALUE;
  }
}
