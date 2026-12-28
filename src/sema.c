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

static Node *new_cast_node(Node *expr, Type *ty, CastKind kind) {
  Node *node = calloc(1, sizeof(Node));
  node->kind = ND_CAST;
  node->tok = expr->tok;
  node->lhs = expr;
  node->ty = copy_type(ty);
  node->category = VC_RVALUE;
  node->cast_kind = kind;
  node->next = expr->next;
  return node;
}

// Apply array/function decay and lvalue conversion as value casts.
Node *sema_value(Node *node) {
  if (!node)
    return NULL;
  add_type(node);
  if (!node->ty)
    return node;

  Type *ty = node->ty;
  if (ty->kind == TY_ARRAY || ty->kind == TY_VLA)
    return new_cast_node(node, type_decay(ty), CAST_ARRAY_TO_POINTER);
  if (ty->kind == TY_FUNC)
    return new_cast_node(node, type_decay(ty), CAST_FUNCTION_TO_POINTER);
  if (node->category == VC_LVALUE)
    return new_cast_node(node, unqualified_type(ty), CAST_LVALUE_TO_RVALUE);
  return node;
}

static Node *new_cast_impl(Node *expr, Type *ty, bool explicit) {
  expr = sema_value(expr);
  if (!expr)
    return NULL;

  CastKind kind =
      explicit ? CAST_EXPLICIT : classify_implicit_cast(expr->ty, ty);
  return new_cast_node(expr, ty, kind);
}

// Implicit conversion inserted by semantic analysis.
Node *new_cast(Node *expr, Type *ty) { return new_cast_impl(expr, ty, false); }

// Explicit cast from `(type-name) expr` in the parser.
Node *new_explicit_cast(Node *expr, Type *ty) {
  return new_cast_impl(expr, ty, true);
}

// Integer promotion and usual arithmetic conversions (C11 6.3.1.8).

static Member *bitfield_member(Node *node) {
  if (node && node->kind == ND_CAST && node->cast_kind == CAST_LVALUE_TO_RVALUE)
    node = node->lhs;
  if (node && node->kind == ND_MEMBER && node->member &&
      node->member->is_bitfield)
    return node->member;
  return NULL;
}

Node *integer_promotion(Node *node) {
  if (!node || !node->ty || !is_integer(node->ty))
    return node;

  Member *mem = bitfield_member(node);
  Type *promoted = NULL;
  if (mem && unwrap_atomic(mem->ty)->kind == TY_UINT &&
      mem->bit_width < type_size(ty_int) * 8)
    // Narrow unsigned bit-fields fit in int; 32-bit ones stay unsigned.
    promoted = ty_int;
  else
    promoted = type_integer_promotion(node->ty);

  if (!promoted || is_same_type(promoted, node->ty))
    return node;
  return new_cast(node, promoted);
}

Type *sema_usual_arith_conv(Node **lhs, Node **rhs) {
  if (!is_flonum((*lhs)->ty) && !is_flonum((*rhs)->ty)) {
    *lhs = integer_promotion(*lhs);
    *rhs = integer_promotion(*rhs);
  }
  Type *ty = type_usual_arithmetic_conversion((*lhs)->ty, (*rhs)->ty);
  if (!is_same_type((*lhs)->ty, ty))
    *lhs = new_cast(*lhs, ty);
  if (!is_same_type((*rhs)->ty, ty))
    *rhs = new_cast(*rhs, ty);
  return ty;
}

Node *sema_unary_plus(Node *node) {
  node = sema_value(node);
  if (!is_numeric(node->ty))
    error_tok(node->tok, "invalid operand to unary +");
  return integer_promotion(node);
}

static void sema_integer_binary_check(Node *lhs, Node *rhs) {
  if (!is_integer(rhs->ty) || !is_integer(lhs->ty))
    error_tok((!is_integer(rhs->ty)) ? rhs->tok : lhs->tok,
              "invalid operands to binary operator");
}

void sema_arithmetic(Node *node) {
  node->lhs = sema_value(node->lhs);
  node->rhs = sema_value(node->rhs);
  switch (node->kind) {
  case ND_ADD:
  case ND_SUB:
    if (type_base(node->lhs->ty)) {
      node->rhs = integer_promotion(node->rhs);
      node->ty = node->lhs->ty;
      return;
    }
    // fallthrough
  case ND_MUL:
  case ND_DIV:
    if (!is_numeric(node->lhs->ty) || !is_numeric(node->rhs->ty))
      error_tok(node->tok, "invalid operands");
    node->ty = sema_usual_arith_conv(&node->lhs, &node->rhs);
    return;
  case ND_MOD:
  case ND_BITAND:
  case ND_BITOR:
  case ND_BITXOR:
    sema_integer_binary_check(node->lhs, node->rhs);
    node->ty = sema_usual_arith_conv(&node->lhs, &node->rhs);
    return;
  case ND_BITNOT:
    if (!is_integer(node->lhs->ty))
      error_tok(node->lhs->tok,
                "invalid argument type (non-integer) for ~ operation");
    node->lhs = integer_promotion(node->lhs);
    node->ty = node->lhs->ty;
    return;
  case ND_SHL:
  case ND_SHR:
    sema_integer_binary_check(node->lhs, node->rhs);
    node->lhs = integer_promotion(node->lhs);
    node->rhs = integer_promotion(node->rhs);
    node->ty = node->lhs->ty;
    return;
  case ND_NEG:
    if (!is_numeric(node->lhs->ty))
      error_tok(node->lhs->tok, "invalid operand to unary -");
    node->lhs = integer_promotion(node->lhs);
    node->ty = node->lhs->ty;
    return;
  default:
    unreachable();
  }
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
  case ND_DEREF:
    if (node->ty && unwrap_atomic(node->ty)->kind == TY_FUNC)
      return VC_FUNCTION;
    return VC_LVALUE;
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
