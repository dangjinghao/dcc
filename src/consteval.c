#include "dcc.h"
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// Normalize an integer bit pattern to the representation of `ty` without
// relying on signed overflow or out-of-range host conversions.
uint64_t convert_int_constant(Type *ty, uint64_t val) {
  if (type_kind(ty) == TY_BOOL)
    return val != 0;
  switch (type_size(ty)) {
  case 1:
    return is_unsigned(ty) ? (uint8_t)val : (uint64_t)(int64_t)(int8_t)val;
  case 2:
    return is_unsigned(ty) ? (uint16_t)val : (uint64_t)(int64_t)(int16_t)val;
  case 4:
    return is_unsigned(ty) ? (uint32_t)val : (uint64_t)(int64_t)(int32_t)val;
  default:
    return val;
  }
}

static int64_t convert_int_signed(Type *ty, uint64_t val) {
  return (int64_t)convert_int_constant(ty, val);
}

static int int_bit_width(Type *ty) {
  int size = type_size(ty);
  return size > 0 ? size * 8 : 0;
}

static int64_t int_min_value(int width) {
  return width == 64 ? INT64_MIN : -((int64_t)1 << (width - 1));
}

static int64_t int_max_value(int width) {
  return width == 64 ? INT64_MAX : ((int64_t)1 << (width - 1)) - 1;
}

static long double round_float(Type *ty, long double val) {
  TypeKind kind = type_kind(ty);
  if (kind == TY_FLOAT)
    return (long double)(float)val;
  if (kind == TY_DOUBLE)
    return (long double)(double)val;
  return val;
}

static bool convert_float_constant(long double val, Type *ty, uint64_t *out) {
  if (type_kind(ty) == TY_BOOL) {
    *out = val != 0;
    return true;
  }
  if (val != val)
    return false;
  if (val >= 9223372036854775808.0L || val < -9223372036854775808.0L)
    return false;
  *out = convert_int_constant(ty, (uint64_t)(int64_t)val);
  return true;
}

static char *eval_reason_message(EvalReason reason) {
  switch (reason) {
  case EVAL_REASON_INT_OVERFLOW:
    return "integer overflow";
  case EVAL_REASON_DIV_ZERO:
    return "division by zero";
  case EVAL_REASON_MOD_ZERO:
    return "remainder by zero";
  case EVAL_REASON_SHIFT_COUNT:
    return "invalid shift count";
  case EVAL_REASON_LEFT_SHIFT:
    return "invalid left shift";
  case EVAL_REASON_BIT_COUNT_ZERO:
    return "bit count of zero is undefined";
  default:
    return "not a compile-time constant";
  }
}

noreturn void eval_error_reason(Expr *node, EvalReason reason) {
  char *msg = eval_reason_message(reason);
  if (!node || !node->tok)
    error("%s", msg);
  error_tok(node->tok, "%s", msg);
}

static noreturn void eval_error(Expr *node) {
  eval_error_reason(node, EVAL_REASON_NONE);
}

typedef enum {
  EVAL_RULES_STATIC,
  EVAL_RULES_ICE,
  EVAL_RULES_GNU_ICE,
} EvalRules;

typedef struct {
  EvalRules rules;
  Expr *bad;
  EvalReason reason;
} EvalCtx;

// Keep the first failure location and reason while unwinding.
static EvalStatus fail_eval_reason(EvalCtx *ctx, Expr *node, EvalStatus status,
                                   EvalReason reason) {
  if (ctx && !ctx->bad) {
    ctx->bad = node;
    ctx->reason = reason;
  }
  return status;
}

static EvalStatus fail_eval(EvalCtx *ctx, Expr *node, EvalStatus status) {
  return fail_eval_reason(ctx, node, status, EVAL_REASON_NONE);
}

static ConstValue make_int(Type *ty, uint64_t val) {
  ConstValue v = {.kind = CONST_INT, .ty = ty};
  v.integer = convert_int_constant(ty, val);
  return v;
}

static ConstValue make_float(Type *ty, long double val) {
  ConstValue v = {.kind = CONST_FLOAT, .ty = ty};
  v.floating = round_float(ty, val);
  return v;
}

static ConstValue make_addr(Type *ty, Expr *base, int64_t offset) {
  ConstValue v = {.kind = CONST_ADDR, .ty = ty};
  v.addr.base = base;
  v.addr.offset = offset;
  return v;
}

static bool value_truth(ConstValue v) {
  switch (v.kind) {
  case CONST_INT:
    return v.integer != 0;
  case CONST_FLOAT:
    return v.floating != 0;
  case CONST_ADDR:
    return v.addr.base || v.addr.offset != 0;
  }
  return false;
}

static bool value_as_float(ConstValue v, Type *ty, long double *out) {
  if (v.kind == CONST_FLOAT) {
    *out = v.floating;
    return true;
  }
  if (v.kind == CONST_INT) {
    *out = is_unsigned(ty) ? (long double)v.integer
                           : (long double)(int64_t)v.integer;
    return true;
  }
  return false;
}

// Internal only: out == NULL checks operands of unevaluated branches.
static EvalStatus eval_node(Expr *node, EvalCtx *ctx, ConstValue *out);
static EvalStatus eval_lval_addr(Expr *node, EvalCtx *ctx, ConstValue *out);

static bool same_addr_base(Expr *a, Expr *b) {
  if (a == b)
    return true;
  if (!a || !b)
    return false;
  if (a->kind == ND_VAR && b->kind == ND_VAR) {
    VarExpr *va = as_var_expr(a);
    VarExpr *vb = as_var_expr(b);
    return va->var == vb->var;
  }
  if (a->kind == ND_LABEL_VAL && b->kind == ND_LABEL_VAL) {
    LabelValExpr *la = as_label_val_expr(a);
    LabelValExpr *lb = as_label_val_expr(b);
    return la->parent_fn == lb->parent_fn && la->label && lb->label &&
           !strcmp(la->label, lb->label);
  }
  return false;
}

static bool signed_mul_overflow(int64_t a, int64_t b, int64_t min,
                                int64_t max) {
  if (a == 0 || b == 0)
    return false;
  if (a > 0)
    return b > 0 ? a > max / b : b < min / a;
  return b > 0 ? a < min / b : a < max / b;
}

// Shared integer arithmetic for ICE and static evaluation.  Signed overflow
// and other undefined operations are rejected using width-aware bounds
// before any host operation that could have UB.
static EvalStatus eval_int_binary(BinaryExpr *node, uint64_t a, uint64_t b,
                                  uint64_t *out, EvalReason *reason) {
  *reason = EVAL_REASON_NONE;
  BinaryOp op = node->base.binary_op;
  Type *ty = node->base.ty;
  if (!ty || !is_integer(ty))
    return EVAL_INVALID;
  int width = int_bit_width(ty);
  if (width <= 0)
    return EVAL_INVALID;

  switch (op) {
  case BO_ADD:
  case BO_SUB:
  case BO_MUL: {
    if (is_unsigned(ty)) {
      // Unsigned arithmetic wraps modulo the target type width.
      uint64_t ua = convert_int_constant(ty, a);
      uint64_t ub = convert_int_constant(ty, b);
      if (op == BO_ADD)
        *out = ua + ub;
      else if (op == BO_SUB)
        *out = ua - ub;
      else
        *out = ua * ub;
      return EVAL_OK;
    }
    int64_t sa = convert_int_signed(ty, a);
    int64_t sb = convert_int_signed(ty, b);
    int64_t min = int_min_value(width);
    int64_t max = int_max_value(width);
    int64_t result;
    if (op == BO_ADD) {
      if ((sb > 0 && sa > max - sb) || (sb < 0 && sa < min - sb))
        goto overflow;
      result = sa + sb;
    } else if (op == BO_SUB) {
      if ((sb < 0 && sa > max + sb) || (sb > 0 && sa < min + sb))
        goto overflow;
      result = sa - sb;
    } else {
      if (signed_mul_overflow(sa, sb, min, max))
        goto overflow;
      result = sa * sb;
    }
    *out = (uint64_t)result;
    return EVAL_OK;
  overflow:
    *reason = EVAL_REASON_INT_OVERFLOW;
    return EVAL_INVALID;
  }
  case BO_DIV:
  case BO_MOD:
    if (is_unsigned(ty)) {
      uint64_t ua = convert_int_constant(ty, a);
      uint64_t ub = convert_int_constant(ty, b);
      if (!ub) {
        *reason = op == BO_DIV ? EVAL_REASON_DIV_ZERO : EVAL_REASON_MOD_ZERO;
        return EVAL_INVALID;
      }
      *out = op == BO_DIV ? ua / ub : ua % ub;
      return EVAL_OK;
    } else {
      int64_t sa = convert_int_signed(ty, a);
      int64_t sb = convert_int_signed(ty, b);
      if (!sb) {
        *reason = op == BO_DIV ? EVAL_REASON_DIV_ZERO : EVAL_REASON_MOD_ZERO;
        return EVAL_INVALID;
      }
      int64_t min = int_min_value(width);
      if (sa == min && sb == -1) {
        *reason = EVAL_REASON_INT_OVERFLOW;
        return EVAL_INVALID;
      }
      *out = op == BO_DIV ? (uint64_t)(sa / sb) : (uint64_t)(sa % sb);
      return EVAL_OK;
    }
  case BO_BITAND:
    *out = a & b;
    return EVAL_OK;
  case BO_BITOR:
    *out = a | b;
    return EVAL_OK;
  case BO_BITXOR:
    *out = a ^ b;
    return EVAL_OK;
  case BO_SHL:
  case BO_SHR: {
    uint64_t shift = b;
    if (shift >= (uint64_t)width) {
      *reason = EVAL_REASON_SHIFT_COUNT;
      return EVAL_INVALID;
    }
    if (op == BO_SHL) {
      if (!is_unsigned(ty)) {
        int64_t sa = convert_int_signed(ty, a);
        if (sa < 0) {
          *reason = EVAL_REASON_LEFT_SHIFT;
          return EVAL_INVALID;
        }
        uint64_t max = (uint64_t)int_max_value(width);
        if (shift && (uint64_t)sa > (max >> shift)) {
          *reason = EVAL_REASON_LEFT_SHIFT;
          return EVAL_INVALID;
        }
        *out = (uint64_t)sa << (unsigned)shift;
      } else {
        *out = convert_int_constant(ty, a) << (unsigned)shift;
      }
      return EVAL_OK;
    }
    if (is_unsigned(ty)) {
      *out = convert_int_constant(ty, a) >> (unsigned)shift;
    } else {
      uint64_t ua = convert_int_constant(ty, a);
      if (shift == 0) {
        *out = ua;
      } else if ((int64_t)ua >= 0) {
        *out = ua >> (unsigned)shift;
      } else {
        // Arithmetic right shift without relying on the host's signed shift.
        *out =
            (ua >> (unsigned)shift) | (~(uint64_t)0 << (64 - (unsigned)shift));
      }
    }
    return EVAL_OK;
  }
  default:
    return EVAL_INVALID;
  }
}

static EvalStatus eval_int_compare(BinaryExpr *node, uint64_t a, uint64_t b,
                                   uint64_t *out) {
  Type *ty = node->lhs->ty;
  if (!ty || !is_integer(ty))
    return EVAL_INVALID;

  a = convert_int_constant(ty, a);
  b = convert_int_constant(ty, b);
  bool result = false;
  switch (node->base.binary_op) {
  case BO_EQ:
    result = a == b;
    break;
  case BO_NE:
    result = a != b;
    break;
  case BO_LT:
    result = is_unsigned(ty)
                 ? a < b
                 : convert_int_signed(ty, a) < convert_int_signed(ty, b);
    break;
  case BO_LE:
    result = is_unsigned(ty)
                 ? a <= b
                 : convert_int_signed(ty, a) <= convert_int_signed(ty, b);
    break;
  default:
    return EVAL_INVALID;
  }
  *out = result;
  return EVAL_OK;
}

// Evaluate the address expression of an lvalue without reading it.
static EvalStatus eval_lval_addr(Expr *node, EvalCtx *ctx, ConstValue *out) {
  if (!node)
    return fail_eval(ctx, node, EVAL_NOT_CONSTANT);

  switch (node->kind) {
  case ND_VAR: {
    VarExpr *var = as_var_expr(node);
    if (!var->var || var->var->kind == OBJ_LOCAL)
      return fail_eval(ctx, node, EVAL_INVALID);
    if (var->var->is_tls)
      return fail_eval(ctx, node, EVAL_NOT_CONSTANT);
    if (out) {
      var->var->is_live = true;
      *out = make_addr(pointer_to(node->ty), node, 0);
    }
    return EVAL_OK;
  }
  case ND_UNARY: {
    UnaryExpr *unary = as_unary_expr(node);
    if (unary->base.unary_op != UO_DEREF)
      return fail_eval(ctx, node, EVAL_INVALID);
    ConstValue tmp;
    EvalStatus st = eval_node(unary->lhs, ctx, out ? &tmp : NULL);
    if (st != EVAL_OK)
      return st;
    if (!out)
      return EVAL_OK;
    if (tmp.kind != CONST_ADDR)
      return fail_eval(ctx, node, EVAL_INVALID);
    *out = tmp;
    return EVAL_OK;
  }
  case ND_MEMBER: {
    MemberExpr *member = as_member_expr(node);
    ConstValue tmp;
    EvalStatus st = eval_lval_addr(member->lhs, ctx, out ? &tmp : NULL);
    if (st != EVAL_OK)
      return st;
    if (!out)
      return EVAL_OK;
    if (tmp.kind != CONST_ADDR)
      return fail_eval(ctx, node, EVAL_INVALID);
    uint64_t off = (uint64_t)tmp.addr.offset + (uint64_t)member->member->offset;
    tmp.addr.offset = (int64_t)off;
    tmp.ty = pointer_to(node->ty);
    *out = tmp;
    return EVAL_OK;
  }
  case ND_BINARY: {
    BinaryExpr *binary = as_binary_expr(node);
    if (binary->base.binary_op != BO_ADD && binary->base.binary_op != BO_SUB)
      return fail_eval(ctx, node, EVAL_INVALID);
    ConstValue tmp;
    EvalStatus st = eval_node(node, ctx, out ? &tmp : NULL);
    if (st != EVAL_OK)
      return st;
    if (!out)
      return EVAL_OK;
    if (tmp.kind != CONST_ADDR)
      return fail_eval(ctx, node, EVAL_INVALID);
    *out = tmp;
    return EVAL_OK;
  }
  default:
    return fail_eval(ctx, node, EVAL_INVALID);
  }
}

static EvalStatus convert_const_value(ConstValue v, Type *src_ty, Type *dst_ty,
                                      EvalCtx *ctx, Expr *self,
                                      ConstValue *out) {
  bool is_static = ctx->rules == EVAL_RULES_STATIC;
  bool is_strict = ctx->rules == EVAL_RULES_ICE;
  if (type_kind(dst_ty) == TY_BOOL) {
    *out = make_int(dst_ty, value_truth(v));
    return EVAL_OK;
  }

  if (is_flonum(dst_ty)) {
    if (!is_static)
      return fail_eval(ctx, self, EVAL_INVALID);
    long double val;
    if (!value_as_float(v, src_ty, &val))
      return fail_eval(ctx, self, EVAL_INVALID);
    *out = make_float(dst_ty, val);
    return EVAL_OK;
  }

  if (is_integer(dst_ty)) {
    if (v.kind == CONST_INT) {
      *out = make_int(dst_ty, v.integer);
      return EVAL_OK;
    }
    if (v.kind == CONST_FLOAT) {
      if (!is_static)
        return fail_eval(ctx, self, EVAL_INVALID);
      uint64_t outv;
      if (!convert_float_constant(v.floating, dst_ty, &outv))
        return fail_eval(ctx, self, EVAL_INVALID);
      *out = make_int(dst_ty, outv);
      return EVAL_OK;
    }
    // Pointer-to-integer cast: keep symbol bases as relocations.
    if (!v.addr.base) {
      *out = make_int(dst_ty, (uint64_t)v.addr.offset);
      return EVAL_OK;
    }
    if (!is_static)
      return fail_eval(ctx, self, EVAL_INVALID);
    int64_t off =
        (int64_t)convert_int_constant(dst_ty, (uint64_t)v.addr.offset);
    *out = make_addr(dst_ty, v.addr.base, off);
    return EVAL_OK;
  }

  if (is_pointer_type(dst_ty)) {
    if (is_strict)
      return fail_eval(ctx, self, EVAL_INVALID);
    if (v.kind == CONST_ADDR) {
      v.ty = dst_ty;
      *out = v;
      return EVAL_OK;
    }
    if (v.kind == CONST_INT) {
      *out = make_addr(dst_ty, NULL, (int64_t)v.integer);
      return EVAL_OK;
    }
  }

  return fail_eval(ctx, self, EVAL_INVALID);
}

static EvalStatus eval_cast(CastExpr *node, EvalCtx *ctx, ConstValue *out) {
  Expr *self = &node->base;
  Expr *lhs = node->lhs;
  if (!lhs)
    return fail_eval(ctx, self, EVAL_INVALID);

  bool is_static = ctx->rules == EVAL_RULES_STATIC;

  if (node->base.cast_kind == CAST_ARRAY_TO_POINTER ||
      node->base.cast_kind == CAST_FUNCTION_TO_POINTER) {
    if (!is_static)
      return fail_eval(ctx, self, EVAL_NOT_CONSTANT);
    ConstValue v;
    EvalStatus st = eval_lval_addr(lhs, ctx, out ? &v : NULL);
    if (st != EVAL_OK)
      return st;
    if (out) {
      v.ty = node->base.ty;
      *out = v;
    }
    return EVAL_OK;
  }
  if (node->base.cast_kind == CAST_LVALUE_TO_RVALUE)
    return fail_eval(ctx, self, EVAL_NOT_CONSTANT);

  // C11 allows a floating literal that is the direct operand of an integer
  // cast (even though floating operations are not allowed in an ICE).
  if (!is_static && lhs->kind == ND_NUM && lhs->ty && is_flonum(lhs->ty)) {
    if (!is_integer(node->base.ty))
      return fail_eval(ctx, self, EVAL_INVALID);
    if (!out)
      return EVAL_OK;
    uint64_t val;
    FloatExpr *fnum = as_float_expr(lhs);
    if (!convert_float_constant(fnum->fval, node->base.ty, &val))
      return fail_eval(ctx, self, EVAL_INVALID);
    *out = make_int(node->base.ty, val);
    return EVAL_OK;
  }

  ConstValue v;
  EvalStatus st = eval_node(lhs, ctx, out ? &v : NULL);
  if (st != EVAL_OK)
    return st;
  if (!out)
    return EVAL_OK;

  return convert_const_value(v, lhs->ty, node->base.ty, ctx, self, out);
}

static EvalStatus eval_compare(BinaryExpr *node, EvalCtx *ctx,
                               ConstValue *out) {
  Expr *self = &node->base;
  BinaryOp op = node->base.binary_op;
  if (!out) {
    EvalStatus st = eval_node(node->lhs, ctx, NULL);
    if (st != EVAL_OK)
      return st;
    return eval_node(node->rhs, ctx, NULL);
  }

  ConstValue l, r;
  EvalStatus st = eval_node(node->lhs, ctx, &l);
  if (st != EVAL_OK)
    return st;
  st = eval_node(node->rhs, ctx, &r);
  if (st != EVAL_OK)
    return st;

  bool is_static = ctx->rules == EVAL_RULES_STATIC;
  if (is_static && (is_flonum(node->lhs->ty) || is_flonum(node->rhs->ty) ||
                    l.kind == CONST_FLOAT || r.kind == CONST_FLOAT)) {
    long double a, b;
    if (!value_as_float(l, node->lhs->ty, &a) ||
        !value_as_float(r, node->rhs->ty, &b))
      return fail_eval(ctx, self, EVAL_INVALID);
    bool result = false;
    switch (op) {
    case BO_EQ:
      result = a == b;
      break;
    case BO_NE:
      result = a != b;
      break;
    case BO_LT:
      result = a < b;
      break;
    case BO_LE:
      result = a <= b;
      break;
    default:
      return fail_eval(ctx, self, EVAL_INVALID);
    }
    *out = make_int(node->base.ty, result);
    return EVAL_OK;
  }

  if (is_pointer_type(node->lhs->ty) || is_pointer_type(node->rhs->ty) ||
      l.kind == CONST_ADDR || r.kind == CONST_ADDR) {
    if (!is_static && ctx->rules == EVAL_RULES_ICE)
      return fail_eval(ctx, self, EVAL_INVALID);
    if (l.kind == CONST_INT && l.integer == 0)
      l = make_addr(node->lhs->ty, NULL, 0);
    if (r.kind == CONST_INT && r.integer == 0)
      r = make_addr(node->rhs->ty, NULL, 0);
    if (l.kind != CONST_ADDR || r.kind != CONST_ADDR)
      return fail_eval(ctx, self, EVAL_INVALID);
    bool result = false;
    if (!same_addr_base(l.addr.base, r.addr.base)) {
      if (op == BO_EQ) {
        *out = make_int(node->base.ty, 0);
        return EVAL_OK;
      }
      if (op == BO_NE) {
        *out = make_int(node->base.ty, 1);
        return EVAL_OK;
      }
      return fail_eval(ctx, self, EVAL_INVALID);
    }
    switch (op) {
    case BO_EQ:
      result = l.addr.offset == r.addr.offset;
      break;
    case BO_NE:
      result = l.addr.offset != r.addr.offset;
      break;
    case BO_LT:
      result = l.addr.offset < r.addr.offset;
      break;
    case BO_LE:
      result = l.addr.offset <= r.addr.offset;
      break;
    default:
      return fail_eval(ctx, self, EVAL_INVALID);
    }
    *out = make_int(node->base.ty, result);
    return EVAL_OK;
  }

  if (l.kind != CONST_INT || r.kind != CONST_INT)
    return fail_eval(ctx, self, EVAL_INVALID);
  uint64_t val;
  st = eval_int_compare(node, l.integer, r.integer, &val);
  if (st != EVAL_OK)
    return fail_eval(ctx, self, st);
  *out = make_int(node->base.ty, val);
  return EVAL_OK;
}

static EvalStatus eval_binary(BinaryExpr *node, EvalCtx *ctx, ConstValue *out) {
  Expr *self = &node->base;
  BinaryOp op = node->base.binary_op;
  bool is_static = ctx->rules == EVAL_RULES_STATIC;
  bool is_strict = ctx->rules == EVAL_RULES_ICE;
  bool is_float = is_flonum(node->base.ty);
  bool is_ptr_sub = op == BO_SUB && is_pointer_type(node->lhs->ty) &&
                    is_pointer_type(node->rhs->ty);
  bool is_ptr_add =
      (op == BO_ADD || op == BO_SUB) && is_pointer_type(node->lhs->ty);

  if (is_float && !is_static)
    return fail_eval(ctx, self, EVAL_INVALID);
  if ((is_ptr_sub || is_ptr_add) && is_strict)
    return fail_eval(ctx, self, EVAL_INVALID);
  if (!is_float && !is_ptr_sub && !is_ptr_add && !is_static &&
      !is_integer(node->base.ty))
    return fail_eval(ctx, self, EVAL_INVALID);

  ConstValue l, r;
  EvalStatus st = eval_node(node->lhs, ctx, out ? &l : NULL);
  if (st != EVAL_OK)
    return st;
  st = eval_node(node->rhs, ctx, out ? &r : NULL);
  if (st != EVAL_OK)
    return st;
  if (!out)
    return EVAL_OK;

  if (is_float) {
    long double a, b;
    if (!value_as_float(l, node->lhs->ty, &a) ||
        !value_as_float(r, node->rhs->ty, &b))
      return fail_eval(ctx, self, EVAL_INVALID);
    long double val;
    switch (op) {
    case BO_ADD:
      val = a + b;
      break;
    case BO_SUB:
      val = a - b;
      break;
    case BO_MUL:
      val = a * b;
      break;
    case BO_DIV:
      // Avoid host division by zero; NAN is 0/0 during bootstrap, so use
      // strtold.
      if (b != 0)
        val = a / b;
      else if (a == 0 || a != a)
        val = strtold("nan", NULL);
      else
        val = (a < 0) != !!signbit(b) ? -INFINITY : INFINITY;
      break;
    default:
      return fail_eval(ctx, self, EVAL_INVALID);
    }
    *out = make_float(node->base.ty, val);
    return EVAL_OK;
  }

  // Pointer subtraction: both operands are addresses of the same base.
  if (is_ptr_sub) {
    if (l.kind != CONST_ADDR || r.kind != CONST_ADDR)
      return fail_eval(ctx, self, EVAL_INVALID);
    if (l.addr.base || r.addr.base) {
      if (!l.addr.base || !r.addr.base || l.addr.base->kind != ND_VAR ||
          r.addr.base->kind != ND_VAR)
        return fail_eval(ctx, self, EVAL_INVALID);
      VarExpr *lbase = as_var_expr(l.addr.base);
      VarExpr *rbase = as_var_expr(r.addr.base);
      if (lbase->var != rbase->var)
        return fail_eval(ctx, self, EVAL_INVALID);
    }
    Type *base = type_base(node->lhs->ty);
    int size = type_size(base);
    if (size <= 0)
      return fail_eval(ctx, self, EVAL_INVALID);
    uint64_t diff = (uint64_t)l.addr.offset - (uint64_t)r.addr.offset;
    *out = make_int(node->base.ty, (uint64_t)((int64_t)diff / size));
    return EVAL_OK;
  }

  // Pointer +/- integer: scale the integer offset by the pointed-to size.
  if (is_ptr_add) {
    if (l.kind != CONST_ADDR || r.kind != CONST_INT)
      return fail_eval(ctx, self, EVAL_INVALID);
    Type *base = type_base(node->lhs->ty);
    int size = type_size(base);
    if (size <= 0)
      return fail_eval(ctx, self, EVAL_INVALID);
    uint64_t delta = (uint64_t)r.integer * (uint64_t)size;
    uint64_t off = op == BO_ADD ? (uint64_t)l.addr.offset + delta
                                : (uint64_t)l.addr.offset - delta;
    *out = make_addr(node->base.ty, l.addr.base, (int64_t)off);
    return EVAL_OK;
  }

  if (l.kind != CONST_INT || r.kind != CONST_INT)
    return fail_eval(ctx, self, EVAL_INVALID);

  uint64_t val;
  EvalReason reason;
  st = eval_int_binary(node, l.integer, r.integer, &val, &reason);
  if (st != EVAL_OK)
    return fail_eval_reason(ctx, self, st, reason);
  *out = make_int(node->base.ty, val);
  return EVAL_OK;
}

static EvalStatus eval_logical(BinaryExpr *node, EvalCtx *ctx,
                               ConstValue *out) {
  BinaryOp op = node->base.binary_op;
  if (!out) {
    EvalStatus st = eval_node(node->lhs, ctx, NULL);
    if (st != EVAL_OK)
      return st;
    return eval_node(node->rhs, ctx, NULL);
  }
  ConstValue l;
  EvalStatus st = eval_node(node->lhs, ctx, &l);
  if (st != EVAL_OK)
    return st;
  bool ltruth = value_truth(l);
  bool short_circuit = op == BO_LOGAND ? !ltruth : ltruth;
  if (short_circuit) {
    if (ctx->rules != EVAL_RULES_STATIC) {
      st = eval_node(node->rhs, ctx, NULL);
      if (st != EVAL_OK)
        return st;
    }
    *out = make_int(node->base.ty, op == BO_LOGOR);
    return EVAL_OK;
  }
  ConstValue r;
  st = eval_node(node->rhs, ctx, &r);
  if (st != EVAL_OK)
    return st;
  *out = make_int(node->base.ty, value_truth(r));
  return EVAL_OK;
}

static EvalStatus eval_comma(BinaryExpr *node, EvalCtx *ctx, ConstValue *out) {
  Expr *self = &node->base;
  if (!out) {
    EvalStatus st = eval_node(node->lhs, ctx, NULL);
    if (st != EVAL_OK)
      return st;
    return eval_node(node->rhs, ctx, NULL);
  }
  if (ctx->rules == EVAL_RULES_ICE)
    return fail_eval(ctx, self, EVAL_INVALID);
  ConstValue discard;
  EvalStatus st = eval_node(node->lhs, ctx, &discard);
  if (st != EVAL_OK)
    return st;
  ConstValue v;
  st = eval_node(node->rhs, ctx, &v);
  if (st != EVAL_OK)
    return st;
  if (is_integer(node->base.ty) && v.kind == CONST_INT) {
    v.integer = convert_int_constant(node->base.ty, v.integer);
    v.ty = node->base.ty;
  }
  *out = v;
  return EVAL_OK;
}

static EvalStatus eval_binary_node(Expr *node, EvalCtx *ctx, ConstValue *out) {
  BinaryExpr *binary = as_binary_expr(node);
  switch (binary->base.binary_op) {
  case BO_ADD:
  case BO_SUB:
  case BO_MUL:
  case BO_DIV:
  case BO_MOD:
  case BO_BITAND:
  case BO_BITOR:
  case BO_BITXOR:
  case BO_SHL:
  case BO_SHR:
    return eval_binary(binary, ctx, out);
  case BO_EQ:
  case BO_NE:
  case BO_LT:
  case BO_LE:
    return eval_compare(binary, ctx, out);
  case BO_LOGAND:
  case BO_LOGOR:
    return eval_logical(binary, ctx, out);
  case BO_COMMA:
    return eval_comma(binary, ctx, out);
  default:
    return fail_eval(ctx, node, EVAL_NOT_CONSTANT);
  }
}

static EvalStatus eval_unary(UnaryExpr *node, EvalCtx *ctx, ConstValue *out) {
  Expr *self = &node->base;
  UnaryOp op = node->base.unary_op;
  if (!out) {
    EvalStatus st = eval_node(node->lhs, ctx, NULL);
    if (st != EVAL_OK)
      return st;
    if (op == UO_NEG && is_flonum(node->base.ty) &&
        ctx->rules != EVAL_RULES_STATIC)
      return fail_eval(ctx, self, EVAL_INVALID);
    return EVAL_OK;
  }

  ConstValue v;
  EvalStatus st = eval_node(node->lhs, ctx, &v);
  if (st != EVAL_OK)
    return st;
  if (op == UO_NOT) {
    *out = make_int(node->base.ty, !value_truth(v));
    return EVAL_OK;
  }

  if (op == UO_NEG && is_flonum(node->base.ty)) {
    if (ctx->rules != EVAL_RULES_STATIC)
      return fail_eval(ctx, self, EVAL_INVALID);
    if (v.kind != CONST_FLOAT)
      return fail_eval(ctx, self, EVAL_INVALID);
    *out = make_float(node->base.ty, -v.floating);
    return EVAL_OK;
  }
  if (v.kind != CONST_INT)
    return fail_eval(ctx, self, EVAL_INVALID);
  if (op == UO_NEG) {
    Type *ty = node->base.ty;
    if (!ty || !is_integer(ty))
      return fail_eval(ctx, self, EVAL_INVALID);
    int width = int_bit_width(ty);
    if (width <= 0)
      return fail_eval(ctx, self, EVAL_INVALID);
    if (is_unsigned(ty)) {
      uint64_t ua = convert_int_constant(ty, v.integer);
      *out = make_int(node->base.ty, (uint64_t)0 - ua);
      return EVAL_OK;
    }
    int64_t sa = convert_int_signed(ty, v.integer);
    if (sa == int_min_value(width))
      return fail_eval_reason(ctx, self, EVAL_INVALID,
                              EVAL_REASON_INT_OVERFLOW);
    *out = make_int(node->base.ty, (uint64_t)0 - (uint64_t)sa);
    return EVAL_OK;
  }
  if (op == UO_BITNOT) {
    *out = make_int(node->base.ty, ~v.integer);
    return EVAL_OK;
  }
  return fail_eval(ctx, self, EVAL_INVALID);
}

static EvalStatus eval_unary_node(Expr *node, EvalCtx *ctx, ConstValue *out) {
  UnaryExpr *unary = as_unary_expr(node);
  Expr *self = &unary->base;
  UnaryOp op = unary->base.unary_op;
  switch (op) {
  case UO_NEG:
  case UO_BITNOT:
  case UO_NOT:
    return eval_unary(unary, ctx, out);
  case UO_ADDR:
  case UO_DEREF: {
    if (ctx->rules != EVAL_RULES_STATIC ||
        (op == UO_DEREF && unary->base.ty->kind != TY_ARRAY))
      return fail_eval(ctx, self, EVAL_NOT_CONSTANT);
    Expr *target = op == UO_ADDR ? unary->lhs : self;
    ConstValue v;
    EvalStatus st = eval_lval_addr(target, ctx, out ? &v : NULL);
    if (st != EVAL_OK)
      return st;
    if (out) {
      v.ty = unary->base.ty;
      *out = v;
    }
    return EVAL_OK;
  }
  default:
    return fail_eval(ctx, self, EVAL_NOT_CONSTANT);
  }
}

static EvalStatus eval_node(Expr *node, EvalCtx *ctx, ConstValue *out) {
  if (!node)
    return fail_eval(ctx, node, EVAL_NOT_CONSTANT);
  if (ctx->rules == EVAL_RULES_ICE && (!node->ty || !is_integer(node->ty)))
    return fail_eval(ctx, node, EVAL_INVALID);
  if (ctx->rules == EVAL_RULES_GNU_ICE && node->ty && is_flonum(node->ty))
    return fail_eval(ctx, node, EVAL_NOT_CONSTANT);

  switch (node->kind) {
  case ND_NUM: {
    if (is_flonum(node->ty)) {
      if (ctx->rules != EVAL_RULES_STATIC)
        return fail_eval(ctx, node, EVAL_INVALID);
      FloatExpr *num = as_float_expr(node);
      if (out)
        *out = make_float(node->ty, num->fval);
      return EVAL_OK;
    }
    IntegerExpr *num = as_integer_expr(node);
    if (out)
      *out = make_int(node->ty, num->val);
    return EVAL_OK;
  }

  case ND_BINARY:
    return eval_binary_node(node, ctx, out);

  case ND_UNARY:
    return eval_unary_node(node, ctx, out);

  case ND_COND: {
    CondExpr *cond_node = as_cond_expr(node);
    if (!out) {
      EvalStatus st = eval_node(cond_node->cond, ctx, NULL);
      if (st != EVAL_OK)
        return st;
      if (cond_node->then) {
        st = eval_node(cond_node->then, ctx, NULL);
        if (st != EVAL_OK)
          return st;
      }
      return eval_node(cond_node->_else, ctx, NULL);
    }
    if (ctx->rules == EVAL_RULES_GNU_ICE && is_flonum(cond_node->base.ty))
      return fail_eval(ctx, node, EVAL_INVALID);
    ConstValue cond;
    EvalStatus st = eval_node(cond_node->cond, ctx, &cond);
    if (st != EVAL_OK)
      return st;
    bool truth = value_truth(cond);
    Expr *chosen = truth ? cond_node->then : cond_node->_else;
    Expr *other = truth ? cond_node->_else : cond_node->then;
    if (ctx->rules != EVAL_RULES_STATIC && other) {
      st = eval_node(other, ctx, NULL);
      if (st != EVAL_OK)
        return st;
    }
    ConstValue v;
    if (!chosen) {
      // GNU a ?: b: convert the already evaluated condition to the result type.
      st = convert_const_value(cond, cond_node->cond->ty, cond_node->base.ty,
                               ctx, node, &v);
    } else {
      st = eval_node(chosen, ctx, &v);
    }
    if (st != EVAL_OK)
      return st;
    if (is_integer(cond_node->base.ty)) {
      if (v.kind != CONST_INT)
        return fail_eval(ctx, node, EVAL_INVALID);
      v.integer = convert_int_constant(cond_node->base.ty, v.integer);
    } else if (is_flonum(cond_node->base.ty)) {
      if (v.kind != CONST_FLOAT)
        return fail_eval(ctx, node, EVAL_INVALID);
      v.floating = round_float(cond_node->base.ty, v.floating);
    }
    v.ty = cond_node->base.ty;
    *out = v;
    return EVAL_OK;
  }

  case ND_CAST:
    return eval_cast(as_cast_expr(node), ctx, out);

  case ND_EXPECT:
    return eval_node(as_expect_expr(node)->value, ctx, out);

  case ND_BIT_COUNT: {
    BitCountExpr *bit_count = as_bit_count_expr(node);
    ConstValue v;
    EvalStatus st = eval_node(bit_count->arg, ctx, out ? &v : NULL);
    if (st != EVAL_OK)
      return st;
    // Unevaluated branches still check the argument tree but do not diagnose
    // the zero argument's undefined result.
    if (!out)
      return EVAL_OK;
    if (v.kind != CONST_INT)
      return fail_eval(ctx, node, EVAL_INVALID);
    if (!v.integer)
      return fail_eval_reason(ctx, node, EVAL_INVALID,
                              EVAL_REASON_BIT_COUNT_ZERO);
    uint64_t mask = bit_count->trailing
                        ? 1
                        : 1ULL << (int_bit_width(bit_count->arg->ty) - 1);
    int count = 0;
    // Count leading/trailing zero bits within the argument's unsigned width.
    while (!(v.integer & mask)) {
      mask = bit_count->trailing ? mask << 1 : mask >> 1;
      count++;
    }
    *out = make_int(node->ty, (uint64_t)count);
    return EVAL_OK;
  }

  case ND_LABEL_VAL: {
    LabelValExpr *label = as_label_val_expr(node);
    if (ctx->rules != EVAL_RULES_STATIC)
      return fail_eval(ctx, node, EVAL_NOT_CONSTANT);
    if (!label->parent_fn || !label->parent_fn->is_live)
      return fail_eval(ctx, node, EVAL_INVALID);
    if (out)
      *out = make_addr(node->ty, node, 0);
    return EVAL_OK;
  }

  case ND_VAR: {
    VarExpr *var = as_var_expr(node);
    if (ctx->rules != EVAL_RULES_STATIC)
      return fail_eval(ctx, node, EVAL_NOT_CONSTANT);
    TypeKind var_kind = type_kind(var->var->ty);
    if ((var_kind != TY_ARRAY && var_kind != TY_FUNC) ||
        var->var->kind == OBJ_LOCAL || var->var->is_tls)
      return fail_eval(ctx, node, EVAL_NOT_CONSTANT);
    if (out) {
      var->var->is_live = true;
      *out = make_addr(node->ty, node, 0);
    }
    return EVAL_OK;
  }

  case ND_MEMBER: {
    MemberExpr *member = as_member_expr(node);
    if (ctx->rules != EVAL_RULES_STATIC || member->base.ty->kind != TY_ARRAY)
      return fail_eval(ctx, node, EVAL_NOT_CONSTANT);
    ConstValue v;
    EvalStatus st = eval_lval_addr(node, ctx, out ? &v : NULL);
    if (st != EVAL_OK)
      return st;
    if (out) {
      v.ty = member->base.ty;
      *out = v;
    }
    return EVAL_OK;
  }

  default:
    return fail_eval(ctx, node, EVAL_NOT_CONSTANT);
  }
}

static ConstValue eval_static_expr(Expr *node) {
  EvalCtx ctx = {.rules = EVAL_RULES_STATIC};
  ConstValue v;
  if (eval_node(node, &ctx, &v) != EVAL_OK)
    eval_error_reason(ctx.bad ? ctx.bad : node,
                      ctx.bad ? ctx.reason : EVAL_REASON_NONE);
  return v;
}

// Return the checked initializer tree only for a compatible direct file-scope
// compound literal wrapped by an implicit lvalue conversion.
static Initializer *compound_literal_initializer(Expr *expr, Type *dst) {
  if (expr->kind != ND_CAST || expr->cast_kind != CAST_LVALUE_TO_RVALUE)
    return NULL;
  Expr *inner = as_cast_expr(expr)->lhs;
  if (inner->kind != ND_VAR)
    return NULL;
  Obj *var = as_var_expr(inner)->var;
  if (var->kind != OBJ_GLOBAL || !var->is_compound_literal ||
      !is_compatible_unqualified(dst, var->ty))
    return NULL;
  return var->init;
}

// Evaluate the initializer tree's explicit non-aggregate leaves and cache the
// result on each leaf. Omitted members remain zero-initialized without value.
static void eval_static_init(Initializer *init, bool is_bitfield) {
  if (!init)
    return;
  Type *ty = init->ty;
  TypeKind kind = type_kind(ty);

  if (kind == TY_ARRAY) {
    if (init->expr)
      eval_error(init->expr);
    if (!init->children)
      return;
    for (int i = 0; i < ty->array.len; i++)
      eval_static_init(init->children[i], false);
    return;
  }

  if ((kind == TY_STRUCT || kind == TY_UNION) && init->expr) {
    Initializer *lit = compound_literal_initializer(init->expr, init->ty);
    if (!lit)
      eval_error(init->expr);
    // Reuse the literal's checked children and active union member.
    init->children = lit->children;
    init->mem = lit->mem;
    init->expr = NULL;
    return;
  }

  if (kind == TY_STRUCT) {
    if (!init->children)
      return;
    for (Member *m = ty->record->members; m; m = m->next) {
      Initializer *child = init->children[m->idx];
      if (child)
        eval_static_init(child, m->is_bitfield);
    }
    return;
  }

  if (kind == TY_UNION) {
    if (!init->mem || !init->children)
      return;
    Member *m = init->mem;
    eval_static_init(init->children[m->idx], m->is_bitfield);
    return;
  }

  if (!init->expr)
    return;

  ConstValue v = eval_static_expr(init->expr);
  if (is_bitfield && v.kind == CONST_ADDR)
    eval_error(init->expr);

  if (is_flonum(ty)) {
    if (v.kind != CONST_FLOAT)
      eval_error(init->expr);
    v.floating = round_float(ty, v.floating);
  } else if (is_integer(ty)) {
    if (v.kind == CONST_INT)
      v.integer = convert_int_constant(ty, v.integer);
    else if (v.kind == CONST_FLOAT) {
      uint64_t out;
      if (!convert_float_constant(v.floating, ty, &out))
        eval_error(init->expr);
      v.integer = convert_int_constant(ty, out);
      v.kind = CONST_INT;
    } else if (v.kind != CONST_ADDR)
      eval_error(init->expr);
  } else if (is_pointer_type(ty)) {
    if (v.kind != CONST_ADDR)
      eval_error(init->expr);
  } else {
    eval_error(init->expr);
  }

  v.ty = init->ty;
  ConstValue *cv = calloc(1, sizeof(ConstValue));
  *cv = v;
  init->value = cv;
}

void sema_static_initializer(Initializer *init) {
  eval_static_init(init, false);
}

static EvalStatus record_failure(EvalFailure *failure, EvalStatus status,
                                 Expr *node, EvalReason reason) {
  if (failure) {
    failure->node = node;
    failure->reason = reason;
  }
  return status;
}

static EvalStatus eval_constant(Expr *node, EvalRules rules, int64_t *out,
                                EvalFailure *failure) {
  EvalCtx ctx = {.rules = rules};
  ConstValue v;
  EvalStatus st = eval_node(node, &ctx, &v);
  if (st != EVAL_OK)
    return record_failure(failure, st, ctx.bad ? ctx.bad : node,
                          ctx.bad ? ctx.reason : EVAL_REASON_NONE);
  if (v.kind == CONST_INT) {
    if (out)
      *out = (int64_t)v.integer;
    return record_failure(failure, EVAL_OK, NULL, EVAL_REASON_NONE);
  }
  if (rules == EVAL_RULES_GNU_ICE && v.kind == CONST_ADDR && !v.addr.base) {
    if (out)
      *out = v.addr.offset;
    return record_failure(failure, EVAL_OK, NULL, EVAL_REASON_NONE);
  }
  return record_failure(failure, EVAL_INVALID, ctx.bad ? ctx.bad : node,
                        EVAL_REASON_NONE);
}

EvalStatus eval_ice(Expr *node, int64_t *out, EvalFailure *failure) {
  return eval_constant(node, EVAL_RULES_ICE, out, failure);
}

bool try_fold_integer(Expr *node, int64_t *out) {
  return eval_constant(node, EVAL_RULES_STATIC, out, NULL) == EVAL_OK;
}

// GNU array bounds historically allow constant pointer arithmetic and an
// evaluated comma in addition to integer ICEs.  Floating subexpressions fall
// back to runtime VLA evaluation; only direct integer casts of floating
// literals are accepted as constants.
EvalStatus eval_array_len(Expr *node, int64_t *out, EvalFailure *failure) {
  if (node && node->ty && is_flonum(node->ty))
    return record_failure(failure, EVAL_INVALID, node, EVAL_REASON_NONE);
  return eval_constant(node, EVAL_RULES_GNU_ICE, out, failure);
}

static bool is_unqualified_void_pointer(Type *ty) {
  if (!ty || type_kind(ty) != TY_PTR || type_quals(ty))
    return false;
  Type *base = type_base(ty);
  return base && type_kind(base) == TY_VOID && type_quals(base) == 0;
}

bool is_null_pointer_constant(Expr *node) {
  if (!node)
    return false;

  int64_t val;
  if (node->kind == ND_CAST && is_unqualified_void_pointer(node->ty)) {
    CastExpr *cast = as_cast_expr(node);
    return cast->lhs && eval_ice(cast->lhs, &val, NULL) == EVAL_OK && val == 0;
  }

  if (!node->ty || !is_integer(node->ty))
    return false;
  return eval_ice(node, &val, NULL) == EVAL_OK && val == 0;
}
