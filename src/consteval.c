#include "dcc.h"
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// Normalize an integer bit pattern to the representation of `ty` without
// relying on signed overflow or out-of-range host conversions.
static uint64_t convert_int_constant(Type *ty, uint64_t val) {
  ty = unwrap_atomic(ty);
  if (ty->kind == TY_BOOL)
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
  ty = unwrap_atomic(ty);
  int size = type_size(ty);
  return size > 0 ? size * 8 : 0;
}

static long double round_float(Type *ty, long double val) {
  ty = unwrap_atomic(ty);
  if (ty->kind == TY_FLOAT)
    return (long double)(float)val;
  if (ty->kind == TY_DOUBLE)
    return (long double)(double)val;
  return val;
}

static bool convert_float_constant(long double val, Type *ty, uint64_t *out) {
  ty = unwrap_atomic(ty);
  if (ty->kind == TY_BOOL) {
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

static noreturn void const_error(Node *node) {
  if (!node)
    error("not a compile-time constant");
  error_tok(node->tok, "not a compile-time constant");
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

static ConstValue make_addr(Type *ty, Node *base, int64_t offset) {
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

static long double value_as_float(ConstValue v, Type *ty, Node *node) {
  if (v.kind == CONST_FLOAT)
    return v.floating;
  if (v.kind == CONST_INT)
    return is_unsigned(unwrap_atomic(ty)) ? (long double)v.integer
                                          : (long double)(int64_t)v.integer;
  const_error(node);
}

static ConstValue eval_node(Node *node, bool allow_addr);
static ConstValue eval_lval_addr(Node *node);

static bool same_addr_base(Node *a, Node *b) {
  if (a == b)
    return true;
  if (!a || !b)
    return false;
  if (a->kind == ND_VAR && b->kind == ND_VAR)
    return a->var == b->var;
  if (a->kind == ND_LABEL_VAL && b->kind == ND_LABEL_VAL)
    return a->parent_fn == b->parent_fn && a->label && b->label &&
           !strcmp(a->label, b->label);
  return false;
}

// Evaluate the address expression of an lvalue without reading it.
static ConstValue eval_lval_addr(Node *node) {
  switch (node->kind) {
  case ND_VAR:
    if (node->var->kind == OBJ_LOCAL)
      const_error(node);
    node->var->is_live = true;
    return make_addr(pointer_to(node->ty), node, 0);
  case ND_DEREF: {
    ConstValue v = eval_node(node->lhs, true);
    if (v.kind != CONST_ADDR)
      const_error(node);
    return v;
  }
  case ND_MEMBER: {
    ConstValue v = eval_lval_addr(node->lhs);
    uint64_t off = (uint64_t)v.addr.offset + (uint64_t)node->member->offset;
    v.addr.offset = (int64_t)off;
    v.ty = pointer_to(node->ty);
    return v;
  }
  case ND_ADD:
  case ND_SUB: {
    ConstValue v = eval_node(node, true);
    if (v.kind != CONST_ADDR)
      const_error(node);
    return v;
  }
  default:
    const_error(node);
  }
}

static ConstValue eval_cast(Node *node, bool allow_addr) {
  Node *lhs = node->lhs;
  if (node->cast_kind == CAST_ARRAY_TO_POINTER ||
      node->cast_kind == CAST_FUNCTION_TO_POINTER) {
    if (!allow_addr)
      const_error(node);
    ConstValue v = eval_lval_addr(lhs);
    v.ty = node->ty;
    return v;
  }
  if (node->cast_kind == CAST_LVALUE_TO_RVALUE)
    const_error(node);

  ConstValue v = eval_node(lhs, allow_addr);
  Type *dst = unwrap_atomic(node->ty);
  Type *src = unwrap_atomic(lhs->ty);

  if (dst->kind == TY_BOOL)
    return make_int(node->ty, value_truth(v));

  if (is_flonum(dst)) {
    long double val;
    if (v.kind == CONST_FLOAT)
      val = v.floating;
    else if (v.kind == CONST_INT)
      val = is_unsigned(src) ? (long double)v.integer
                             : (long double)(int64_t)v.integer;
    else
      const_error(node);
    return make_float(node->ty, val);
  }

  if (is_integer(dst)) {
    if (v.kind == CONST_INT)
      return make_int(node->ty, v.integer);
    if (v.kind == CONST_FLOAT) {
      uint64_t out;
      if (!convert_float_constant(v.floating, dst, &out))
        const_error(node);
      return make_int(node->ty, out);
    }
    // Pointer-to-integer cast: keep symbol bases as relocations.
    if (!v.addr.base)
      return make_int(node->ty, (uint64_t)v.addr.offset);
    int64_t off = (int64_t)convert_int_constant(dst, (uint64_t)v.addr.offset);
    return make_addr(node->ty, v.addr.base, off);
  }

  if (is_pointer_type(node->ty)) {
    if (v.kind == CONST_ADDR) {
      v.ty = node->ty;
      return v;
    }
    if (v.kind == CONST_INT)
      return make_addr(node->ty, NULL, (int64_t)v.integer);
    const_error(node);
  }

  const_error(node);
}

static ConstValue eval_compare(Node *node, bool allow_addr) {
  ConstValue l = eval_node(node->lhs, allow_addr);
  ConstValue r = eval_node(node->rhs, allow_addr);
  bool result = false;

  if (is_flonum(node->lhs->ty) || is_flonum(node->rhs->ty) ||
      l.kind == CONST_FLOAT || r.kind == CONST_FLOAT) {
    long double a = value_as_float(l, node->lhs->ty, node);
    long double b = value_as_float(r, node->rhs->ty, node);
    switch (node->kind) {
    case ND_EQ:
      result = a == b;
      break;
    case ND_NE:
      result = a != b;
      break;
    case ND_LT:
      result = a < b;
      break;
    case ND_LE:
      result = a <= b;
      break;
    default:
      unreachable();
    }
    return make_int(node->ty, result);
  }

  if (is_pointer_type(node->lhs->ty) || is_pointer_type(node->rhs->ty) ||
      l.kind == CONST_ADDR || r.kind == CONST_ADDR) {
    if (l.kind == CONST_INT && l.integer == 0)
      l = make_addr(node->lhs->ty, NULL, 0);
    if (r.kind == CONST_INT && r.integer == 0)
      r = make_addr(node->rhs->ty, NULL, 0);
    if (l.kind != CONST_ADDR || r.kind != CONST_ADDR)
      const_error(node);
    if (!same_addr_base(l.addr.base, r.addr.base)) {
      if (node->kind == ND_EQ)
        return make_int(node->ty, 0);
      if (node->kind == ND_NE)
        return make_int(node->ty, 1);
      const_error(node);
    }
    switch (node->kind) {
    case ND_EQ:
      result = l.addr.offset == r.addr.offset;
      break;
    case ND_NE:
      result = l.addr.offset != r.addr.offset;
      break;
    case ND_LT:
      result = l.addr.offset < r.addr.offset;
      break;
    case ND_LE:
      result = l.addr.offset <= r.addr.offset;
      break;
    default:
      unreachable();
    }
    return make_int(node->ty, result);
  }

  if (l.kind != CONST_INT || r.kind != CONST_INT)
    const_error(node);

  Type *ty = unwrap_atomic(node->lhs->ty);
  uint64_t a = convert_int_constant(ty, l.integer);
  uint64_t b = convert_int_constant(ty, r.integer);
  switch (node->kind) {
  case ND_EQ:
    result = a == b;
    break;
  case ND_NE:
    result = a != b;
    break;
  case ND_LT:
    result = is_unsigned(ty)
                 ? a < b
                 : convert_int_signed(ty, a) < convert_int_signed(ty, b);
    break;
  case ND_LE:
    result = is_unsigned(ty)
                 ? a <= b
                 : convert_int_signed(ty, a) <= convert_int_signed(ty, b);
    break;
  default:
    unreachable();
  }
  return make_int(node->ty, result);
}

static ConstValue eval_binary(Node *node, bool allow_addr) {
  // Pointer subtraction: both operands are addresses of the same base.
  if (node->kind == ND_SUB && is_pointer_type(node->lhs->ty) &&
      is_pointer_type(node->rhs->ty)) {
    ConstValue l = eval_node(node->lhs, allow_addr);
    ConstValue r = eval_node(node->rhs, allow_addr);
    if (l.kind != CONST_ADDR || r.kind != CONST_ADDR)
      const_error(node);
    if (l.addr.base || r.addr.base) {
      if (!l.addr.base || !r.addr.base || l.addr.base->kind != ND_VAR ||
          r.addr.base->kind != ND_VAR || l.addr.base->var != r.addr.base->var)
        const_error(node);
    }
    Type *base = type_base(node->lhs->ty);
    int size = type_size(base);
    if (size <= 0)
      const_error(node);
    uint64_t diff = (uint64_t)l.addr.offset - (uint64_t)r.addr.offset;
    return make_int(node->ty, (uint64_t)((int64_t)diff / size));
  }

  // Pointer +/- integer: scale the integer offset by the pointed-to size.
  if ((node->kind == ND_ADD || node->kind == ND_SUB) &&
      is_pointer_type(node->lhs->ty)) {
    ConstValue l = eval_node(node->lhs, allow_addr);
    ConstValue r = eval_node(node->rhs, allow_addr);
    if (l.kind != CONST_ADDR || r.kind != CONST_INT)
      const_error(node);
    Type *base = type_base(node->lhs->ty);
    int size = type_size(base);
    if (size <= 0)
      const_error(node);
    uint64_t delta = (uint64_t)r.integer * (uint64_t)size;
    uint64_t off = node->kind == ND_ADD ? (uint64_t)l.addr.offset + delta
                                        : (uint64_t)l.addr.offset - delta;
    return make_addr(node->ty, l.addr.base, (int64_t)off);
  }

  if (is_flonum(node->ty)) {
    ConstValue l = eval_node(node->lhs, allow_addr);
    ConstValue r = eval_node(node->rhs, allow_addr);
    long double a = value_as_float(l, node->lhs->ty, node);
    long double b = value_as_float(r, node->rhs->ty, node);
    long double val;
    switch (node->kind) {
    case ND_ADD:
      val = a + b;
      break;
    case ND_SUB:
      val = a - b;
      break;
    case ND_MUL:
      val = a * b;
      break;
    case ND_DIV:
      if (b == 0)
        const_error(node);
      val = a / b;
      break;
    default:
      const_error(node);
    }
    return make_float(node->ty, val);
  }

  ConstValue l = eval_node(node->lhs, allow_addr);
  ConstValue r = eval_node(node->rhs, allow_addr);
  if (l.kind != CONST_INT || r.kind != CONST_INT)
    const_error(node);

  Type *ty = unwrap_atomic(node->ty);
  int width = int_bit_width(ty);
  uint64_t a = l.integer;
  uint64_t b = r.integer;
  uint64_t out;
  switch (node->kind) {
  case ND_ADD:
    out = a + b;
    break;
  case ND_SUB:
    out = a - b;
    break;
  case ND_MUL:
    out = a * b;
    break;
  case ND_DIV:
  case ND_MOD:
    if (b == 0)
      const_error(node);
    if (is_unsigned(ty)) {
      out = node->kind == ND_DIV ? a / b : a % b;
    } else {
      int64_t sa = convert_int_signed(ty, a);
      int64_t sb = convert_int_signed(ty, b);
      if (sb == -1) {
        int64_t min = width == 64 ? INT64_MIN : -((int64_t)1 << (width - 1));
        if (sa == min) {
          if (node->kind == ND_DIV)
            const_error(node);
          out = 0;
          break;
        }
      }
      out = node->kind == ND_DIV ? (uint64_t)(sa / sb) : (uint64_t)(sa % sb);
    }
    break;
  case ND_BITAND:
    out = a & b;
    break;
  case ND_BITOR:
    out = a | b;
    break;
  case ND_BITXOR:
    out = a ^ b;
    break;
  case ND_SHL:
    if (width <= 0 || b >= (uint64_t)width)
      const_error(node);
    out = a << (unsigned)b;
    break;
  case ND_SHR:
    if (width <= 0 || b >= (uint64_t)width)
      const_error(node);
    if (is_unsigned(ty)) {
      out = convert_int_constant(ty, a) >> (unsigned)b;
    } else {
      out = (uint64_t)((int64_t)a >> (unsigned)b);
    }
    break;
  default:
    unreachable();
  }
  return make_int(node->ty, out);
}

static ConstValue eval_unary(Node *node, bool allow_addr) {
  ConstValue v = eval_node(node->lhs, allow_addr);
  if (node->kind == ND_NOT)
    return make_int(node->ty, !value_truth(v));

  if (node->kind == ND_NEG && is_flonum(node->ty)) {
    if (v.kind != CONST_FLOAT)
      const_error(node);
    return make_float(node->ty, -v.floating);
  }
  if (v.kind != CONST_INT)
    const_error(node);
  if (node->kind == ND_NEG)
    return make_int(node->ty, 0 - v.integer);
  if (node->kind == ND_BITNOT)
    return make_int(node->ty, ~v.integer);
  const_error(node);
}

static ConstValue eval_node(Node *node, bool allow_addr) {
  if (!node)
    const_error(node);

  switch (node->kind) {
  case ND_NUM:
    if (is_flonum(node->ty))
      return make_float(node->ty, node->fval);
    return make_int(node->ty, node->val);

  case ND_ADD:
  case ND_SUB:
  case ND_MUL:
  case ND_DIV:
  case ND_MOD:
  case ND_BITAND:
  case ND_BITOR:
  case ND_BITXOR:
  case ND_SHL:
  case ND_SHR:
    return eval_binary(node, allow_addr);

  case ND_EQ:
  case ND_NE:
  case ND_LT:
  case ND_LE:
    return eval_compare(node, allow_addr);

  case ND_NEG:
  case ND_BITNOT:
  case ND_NOT:
    return eval_unary(node, allow_addr);

  case ND_COND: {
    ConstValue cond = eval_node(node->cond, allow_addr);
    ConstValue v = value_truth(cond) ? eval_node(node->then, allow_addr)
                                     : eval_node(node->_else, allow_addr);
    v.ty = node->ty;
    return v;
  }

  case ND_LOGAND: {
    ConstValue l = eval_node(node->lhs, allow_addr);
    if (!value_truth(l))
      return make_int(node->ty, 0);
    ConstValue r = eval_node(node->rhs, allow_addr);
    return make_int(node->ty, value_truth(r));
  }

  case ND_LOGOR: {
    ConstValue l = eval_node(node->lhs, allow_addr);
    if (value_truth(l))
      return make_int(node->ty, 1);
    ConstValue r = eval_node(node->rhs, allow_addr);
    return make_int(node->ty, value_truth(r));
  }

  case ND_COMMA:
    // A constant result cannot hide a runtime operation on the left.
    eval_node(node->lhs, allow_addr);
    return eval_node(node->rhs, allow_addr);

  case ND_CAST:
    return eval_cast(node, allow_addr);

  case ND_ADDR: {
    if (!allow_addr)
      const_error(node);
    ConstValue v = eval_lval_addr(node->lhs);
    v.ty = node->ty;
    return v;
  }

  case ND_LABEL_VAL:
    if (!allow_addr || !node->parent_fn || !node->parent_fn->is_live)
      const_error(node);
    return make_addr(node->ty, node, 0);

  case ND_VAR:
    if (!allow_addr ||
        (unwrap_atomic(node->var->ty)->kind != TY_ARRAY &&
         unwrap_atomic(node->var->ty)->kind != TY_FUNC) ||
        node->var->kind == OBJ_LOCAL)
      const_error(node);
    node->var->is_live = true;
    return make_addr(node->ty, node, 0);

  case ND_MEMBER:
    if (!allow_addr || node->ty->kind != TY_ARRAY)
      const_error(node);
    {
      ConstValue v = eval_lval_addr(node);
      v.ty = node->ty;
      return v;
    }

  case ND_DEREF:
    if (!allow_addr || node->ty->kind != TY_ARRAY)
      const_error(node);
    {
      ConstValue v = eval_lval_addr(node);
      v.ty = node->ty;
      return v;
    }

  default:
    const_error(node);
  }
}

static ConstValue eval_static_expr(Node *node) { return eval_node(node, true); }

// Evaluate the initializer tree's explicit non-aggregate leaves and cache the
// result on each leaf. Omitted members remain zero-initialized without value.
static void eval_static_init(Initializer *init, bool is_bitfield) {
  if (!init)
    return;
  Type *ty = unwrap_atomic(init->ty);

  if (ty->kind == TY_ARRAY) {
    if (init->expr)
      const_error(init->expr);
    if (!init->children)
      return;
    for (int i = 0; i < ty->array.len; i++)
      eval_static_init(init->children[i], false);
    return;
  }

  if (ty->kind == TY_STRUCT) {
    if (init->expr)
      const_error(init->expr);
    if (!init->children)
      return;
    for (Member *m = ty->record->members; m; m = m->next) {
      Initializer *child = init->children[m->idx];
      if (child)
        eval_static_init(child, m->is_bitfield);
    }
    return;
  }

  if (ty->kind == TY_UNION) {
    if (init->expr)
      const_error(init->expr);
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
    const_error(init->expr);

  if (is_flonum(ty)) {
    if (v.kind != CONST_FLOAT)
      const_error(init->expr);
    v.floating = round_float(ty, v.floating);
  } else if (is_integer(ty)) {
    if (v.kind == CONST_INT)
      v.integer = convert_int_constant(ty, v.integer);
    else if (v.kind == CONST_FLOAT) {
      uint64_t out;
      if (!convert_float_constant(v.floating, ty, &out))
        const_error(init->expr);
      v.integer = convert_int_constant(ty, out);
      v.kind = CONST_INT;
    } else if (v.kind != CONST_ADDR)
      const_error(init->expr);
  } else if (is_pointer_type(ty)) {
    if (v.kind != CONST_ADDR)
      const_error(init->expr);
  } else {
    const_error(init->expr);
  }

  v.ty = init->ty;
  ConstValue *cv = calloc(1, sizeof(ConstValue));
  *cv = v;
  init->value = cv;
}

void sema_static_initializer(Initializer *init) {
  eval_static_init(init, false);
}

int64_t eval(Node *node) {
  ConstValue v = eval_node(node, false);
  if (v.kind == CONST_INT)
    return (int64_t)v.integer;
  if (v.kind == CONST_FLOAT) {
    uint64_t out;
    if (!convert_float_constant(v.floating, ty_long, &out))
      const_error(node);
    return (int64_t)out;
  }
  if (v.kind == CONST_ADDR && !v.addr.base)
    return v.addr.offset;
  const_error(node);
}

// Evaluate an integer constant expression without invoking UB on invalid
// subexpressions. When out is NULL, only operand kinds are checked.
static bool eval_const_int(Node *node, uint64_t *out) {
  if (!node || !node->ty || !is_integer(node->ty))
    return false;

  if (node->kind == ND_NUM) {
    if (out)
      *out = convert_int_constant(node->ty, node->val);
    return true;
  }

  if (node->kind == ND_CAST) {
    if (!node->lhs)
      return false;
    // Allow a floating literal as the immediate operand of an integer cast.
    if (node->lhs->kind == ND_NUM && node->lhs->ty && is_flonum(node->lhs->ty))
      return !out || convert_float_constant(node->lhs->fval, node->ty, out);
    uint64_t val;
    if (!eval_const_int(node->lhs, out ? &val : NULL))
      return false;
    if (out)
      *out = convert_int_constant(node->ty, val);
    return true;
  }

  if (node->kind == ND_COND) {
    if (!out)
      return eval_const_int(node->cond, NULL) &&
             eval_const_int(node->then, NULL) &&
             eval_const_int(node->_else, NULL);
    uint64_t cond, val;
    if (!eval_const_int(node->cond, &cond))
      return false;
    Node *chosen = cond ? node->then : node->_else;
    Node *other = cond ? node->_else : node->then;
    if (!eval_const_int(other, NULL) || !eval_const_int(chosen, &val))
      return false;
    *out = convert_int_constant(node->ty, val);
    return true;
  }

  if (node->kind == ND_LOGAND || node->kind == ND_LOGOR) {
    if (!out)
      return eval_const_int(node->lhs, NULL) && eval_const_int(node->rhs, NULL);
    uint64_t lhs, rhs;
    if (!eval_const_int(node->lhs, &lhs))
      return false;
    bool short_circuit = node->kind == ND_LOGAND ? lhs == 0 : lhs != 0;
    bool result = node->kind == ND_LOGOR;
    if (short_circuit) {
      if (!eval_const_int(node->rhs, NULL))
        return false;
    } else if (!eval_const_int(node->rhs, &rhs)) {
      return false;
    } else {
      result = rhs != 0;
    }
    *out = convert_int_constant(node->ty, result);
    return true;
  }

  if (node->kind == ND_NEG || node->kind == ND_BITNOT || node->kind == ND_NOT) {
    uint64_t val;
    if (!eval_const_int(node->lhs, out ? &val : NULL))
      return false;
    if (!out)
      return true;
    if (node->kind == ND_NEG)
      val = 0 - val;
    else if (node->kind == ND_BITNOT)
      val = ~val;
    else
      val = val == 0;
    *out = convert_int_constant(node->ty, val);
    return true;
  }

  switch (node->kind) {
  case ND_ADD:
  case ND_SUB:
  case ND_MUL:
  case ND_DIV:
  case ND_MOD:
  case ND_BITAND:
  case ND_BITOR:
  case ND_BITXOR:
  case ND_SHL:
  case ND_SHR:
  case ND_EQ:
  case ND_NE:
  case ND_LT:
  case ND_LE:
    break;
  default:
    return false;
  }

  uint64_t lhs, rhs;
  if (!eval_const_int(node->lhs, out ? &lhs : NULL) ||
      !eval_const_int(node->rhs, out ? &rhs : NULL))
    return false;
  if (!out)
    return true;

  uint64_t val;
  switch (node->kind) {
  case ND_ADD:
    val = lhs + rhs;
    break;
  case ND_SUB:
    val = lhs - rhs;
    break;
  case ND_MUL:
    val = lhs * rhs;
    break;
  case ND_BITAND:
    val = lhs & rhs;
    break;
  case ND_BITOR:
    val = lhs | rhs;
    break;
  case ND_BITXOR:
    val = lhs ^ rhs;
    break;
  case ND_DIV:
  case ND_MOD:
    if (rhs == 0)
      return false;
    if (is_unsigned(node->ty)) {
      val = node->kind == ND_DIV ? lhs / rhs : lhs % rhs;
    } else {
      int64_t a = (int64_t)lhs, b = (int64_t)rhs;
      if (a == INT64_MIN && b == -1) {
        if (node->kind == ND_DIV)
          return false;
        val = 0;
      } else {
        val = node->kind == ND_DIV ? (uint64_t)(a / b) : (uint64_t)(a % b);
      }
    }
    break;
  case ND_SHL:
  case ND_SHR: {
    int width = type_size(node->ty) * 8;
    if (width <= 0 || rhs >= (uint64_t)width)
      return false;
    if (node->kind == ND_SHL) {
      val = lhs << (unsigned)rhs;
    } else if (is_unsigned(node->ty) || (int64_t)lhs >= 0 || rhs == 0) {
      val = lhs >> (unsigned)rhs;
    } else {
      val = (lhs >> (unsigned)rhs) | (~(uint64_t)0 << (64 - (unsigned)rhs));
    }
    break;
  }
  case ND_EQ:
  case ND_NE:
    val = node->kind == ND_EQ ? lhs == rhs : lhs != rhs;
    break;
  case ND_LT:
  case ND_LE:
    if (is_unsigned(node->lhs->ty))
      val = node->kind == ND_LT ? lhs < rhs : lhs <= rhs;
    else {
      int64_t a = (int64_t)lhs, b = (int64_t)rhs;
      val = node->kind == ND_LT ? a < b : a <= b;
    }
    break;
  }
  *out = convert_int_constant(node->ty, val);
  return true;
}

static bool is_unqualified_void_pointer(Type *ty) {
  ty = unwrap_atomic(ty);
  if (!ty || ty->kind != TY_PTR || ty->quals)
    return false;
  Type *base = unwrap_atomic(ty->ptr.base);
  return base && base->kind == TY_VOID && base->quals == 0;
}

bool is_null_pointer_constant(Node *node) {
  if (!node)
    return false;

  uint64_t val;
  if (node->kind == ND_CAST && is_unqualified_void_pointer(node->ty))
    return node->lhs && eval_const_int(node->lhs, &val) && val == 0;

  if (!node->ty || !is_integer(node->ty))
    return false;
  return eval_const_int(node, &val) && val == 0;
}
