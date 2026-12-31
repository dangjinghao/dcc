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

static Expr *new_cast_node(Expr *expr, Type *ty, CastKind kind) {
  CastExpr *node = new_cast_expr(expr->tok);
  node->lhs = expr;
  node->base.ty = copy_type(ty);
  node->base.category = VC_RVALUE;
  node->base.cast_kind = kind;
  return &node->base;
}

// Apply array/function decay and lvalue conversion as value casts.
Expr *sema_value(Expr *node) {
  if (!node)
    return NULL;
  if (!node->ty)
    return node;

  Type *ty = node->ty;
  if (is_incomplete_enum_type(ty))
    error_tok(node->tok, "incomplete enum type");
  if (ty->kind == TY_ARRAY || ty->kind == TY_VLA)
    return new_cast_node(node, type_decay(ty), CAST_ARRAY_TO_POINTER);
  if (ty->kind == TY_FUNC)
    return new_cast_node(node, type_decay(ty), CAST_FUNCTION_TO_POINTER);
  if (node->category == VC_LVALUE)
    return new_cast_node(node, unqualified_type(ty), CAST_LVALUE_TO_RVALUE);
  return node;
}

static Expr *new_cast_impl(Expr *expr, Type *ty, bool explicit) {
  expr = sema_value(expr);
  if (!expr)
    return NULL;

  CastKind kind =
      explicit ? CAST_EXPLICIT : classify_implicit_cast(expr->ty, ty);
  return new_cast_node(expr, ty, kind);
}

// Implicit conversion inserted by semantic analysis.
Expr *new_cast(Expr *expr, Type *ty) { return new_cast_impl(expr, ty, false); }

// Explicit cast from `(type-name) expr` in the parser.
Expr *new_explicit_cast(Expr *expr, Type *ty) {
  return new_cast_impl(expr, ty, true);
}

// Integer promotion and usual arithmetic conversions (C11 6.3.1.8).

static Member *bitfield_member(Expr *node) {
  if (node && node->kind == ND_CAST) {
    CastExpr *cast = as_cast_expr(node);
    if (cast->base.cast_kind == CAST_LVALUE_TO_RVALUE)
      node = cast->lhs;
  }
  if (node && node->kind == ND_MEMBER) {
    MemberExpr *member = as_member_expr(node);
    if (member->member && member->member->is_bitfield)
      return member->member;
  }
  return NULL;
}

static Type *integer_promoted_type(Expr *node) {
  Member *mem = bitfield_member(node);
  if (mem && is_compatible_unqualified(mem->ty, ty_uint) &&
      mem->bit_width < type_size(ty_int) * 8)
    return ty_int;
  return type_integer_promotion(node->ty);
}

Expr *integer_promotion(Expr *node) {
  if (!node || !node->ty || !is_integer(node->ty))
    return node;

  Type *promoted = integer_promoted_type(node);
  if (!promoted || is_same_type(promoted, node->ty))
    return node;
  return new_cast(node, promoted);
}

static Type *sema_usual_arith_conv(Expr **lhs, Expr **rhs) {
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

Expr *sema_unary_plus(Expr *node) {
  node = sema_value(node);
  if (!is_numeric(node->ty))
    error_tok(node->tok, "invalid operand to unary +");
  return integer_promotion(node);
}

static void sema_integer_binary_check(Expr *lhs, Expr *rhs) {
  if (!is_integer(rhs->ty) || !is_integer(lhs->ty))
    error_tok((!is_integer(rhs->ty)) ? rhs->tok : lhs->tok,
              "invalid operands to binary operator");
}

// Object types exclude functions and incomplete void.
static bool is_object_type(Type *ty) {
  ty = unwrap_atomic(ty);
  return ty && ty->kind != TY_FUNC && ty->kind != TY_VOID;
}

static bool type_has_const(Type *ty) {
  ty = unwrap_atomic(ty);
  if (!ty)
    return false;
  if (ty->quals & QUAL_CONST)
    return true;
  switch (ty->kind) {
  case TY_ARRAY:
    return type_has_const(ty->array.elem);
  case TY_VLA:
    return type_has_const(ty->vla.elem);
  case TY_STRUCT:
  case TY_UNION:
    if (!ty->record || ty->record->state != TAG_COMPLETE)
      return false;
    for (Member *m = ty->record->members; m; m = m->next)
      if (type_has_const(m->ty))
        return true;
    return false;
  default:
    return false;
  }
}

static bool is_complete_object_type(Type *ty) {
  ty = unwrap_atomic(ty);
  if (!ty)
    return false;
  switch (ty->kind) {
  case TY_VOID:
  case TY_FUNC:
    return false;
  case TY_ARRAY:
    return ty->array.len >= 0 && is_complete_object_type(ty->array.elem);
  case TY_VLA:
    return is_complete_object_type(ty->vla.elem);
  case TY_ENUM:
    return !is_incomplete_enum_type(ty);
  case TY_STRUCT:
  case TY_UNION:
    return ty->record && ty->record->state == TAG_COMPLETE;
  default:
    return true;
  }
}

static bool is_va_list_struct(Type *ty) {
  ty = unwrap_atomic(ty);
  if (!ty || ty->kind != TY_STRUCT || (ty->quals & QUAL_CONST) ||
      !is_complete_object_type(ty) || type_size(ty) != 24 ||
      type_align(ty) != 8)
    return false;
  int offsets[] = {0, 4, 8, 16};
  Type *fields[] = {ty_uint, ty_uint, pointer_to(ty_void), pointer_to(ty_void)};
  Member *m = ty->record->members;
  for (int i = 0; i < 4; i++, m = m->next)
    if (!m || m->is_bitfield || m->offset != offsets[i] ||
        !is_same_type(m->ty, fields[i]))
      return false;
  return !m;
}

static bool is_modifiable_lvalue_type(Type *ty) {
  ty = unwrap_atomic(ty);
  if (!ty || ty->kind == TY_ARRAY || ty->kind == TY_VLA)
    return false;
  return is_complete_object_type(ty) && !type_has_const(ty);
}

static void sema_modifiable_lvalue(Expr *node) {
  if (!node || node->kind == ND_VLA_PTR)
    return;
  if (node->category != VC_LVALUE || !is_modifiable_lvalue_type(node->ty))
    error_tok(node->tok, "not a modifiable lvalue");
}

// Qualifiers relevant to pointer assignment; _Atomic is checked separately.
static int qualifier_mask(Type *ty, bool *atomic) {
  int quals = 0;
  for (;;) {
    if (!ty)
      return quals;
    quals |= ty->quals;
    if (is_atomic_type(ty)) {
      *atomic = true;
      ty = unwrap_atomic(ty);
      continue;
    }
    if (ty->kind == TY_ARRAY)
      ty = ty->array.elem;
    else if (ty->kind == TY_VLA)
      ty = ty->vla.elem;
    else
      return quals;
  }
}

static bool pointer_discards_qualifiers(Type *dst, Type *src) {
  bool dst_atomic = false, src_atomic = false;
  int dst_quals = qualifier_mask(dst, &dst_atomic);
  int src_quals = qualifier_mask(src, &src_atomic);
  return (src_quals & ~dst_quals) || (src_atomic && !dst_atomic);
}

Expr *sema_assign_convert(Type *dst, Expr *expr) {
  expr = sema_value(expr);
  if (!expr)
    return NULL;
  Type *target = unqualified_type(dst);
  Type *src = expr->ty;
  if (!src || !target || is_same_type(src, target))
    return expr;

  Type *usrc = unwrap_atomic(src);
  Type *utarget = unwrap_atomic(target);
  if (usrc->kind == TY_VOID || utarget->kind == TY_VOID) {
    if (usrc->kind == TY_VOID && utarget->kind == TY_VOID)
      return expr;
    error_tok(expr->tok, usrc->kind == TY_VOID
                             ? "incompatible assignment: void value"
                             : "incompatible assignment: void destination");
  }

  if (is_agg_type(src) || is_agg_type(target)) {
    if (is_agg_type(src) && is_agg_type(target) &&
        is_compatible_unqualified(src, target))
      return expr;
    error_tok(expr->tok, "incompatible assignment: aggregate types");
  }

  bool src_ptr = is_pointer_type(src);
  // C11 6.5.16.1: _Bool accepts any pointer.
  if (utarget->kind == TY_BOOL && src_ptr)
    return new_cast(expr, target);

  if (is_pointer_type(target)) {
    if (is_flonum(src))
      error_tok(expr->tok, "incompatible assignment: floating to pointer");
    if (is_null_pointer_constant(expr))
      return new_cast(expr, target);
    if (!src_ptr) {
      warn_tok(expr->tok,
               "incompatible pointer/integer conversion in assignment");
      return new_cast(expr, target);
    }
    Type *db = type_base(target);
    Type *sb = type_base(src);
    bool dv = unwrap_atomic(db)->kind == TY_VOID;
    bool sv = unwrap_atomic(sb)->kind == TY_VOID;
    bool compat = is_compatible_unqualified(db, sb) ||
                  (dv && is_object_type(sb)) || (sv && is_object_type(db));
    bool discarded = pointer_discards_qualifiers(db, sb);
    if (!compat)
      warn_tok(expr->tok,
               discarded ? "incompatible pointer types in assignment; discards "
                           "qualifiers"
                         : "incompatible pointer types in assignment");
    else if (discarded)
      warn_tok(expr->tok,
               "assignment discards qualifiers from pointer target type");
    return new_cast(expr, target);
  }

  if (src_ptr) {
    if (is_flonum(target))
      error_tok(expr->tok, "incompatible assignment: pointer to floating");
    if (is_integer(target)) {
      warn_tok(expr->tok,
               "incompatible pointer/integer conversion in assignment");
      return new_cast(expr, target);
    }
    error_tok(expr->tok, "incompatible assignment");
  }

  if (is_numeric(target) && is_numeric(src))
    return new_cast(expr, target);

  error_tok(expr->tok, "incompatible assignment");
}

// Preserve GNU void* and function-pointer byte-wise arithmetic extensions.
static bool is_pointer_arithmetic_base(Type *ty) {
  ty = unwrap_atomic(ty);
  if (!ty)
    return false;
  if (ty->kind == TY_VOID || ty->kind == TY_FUNC)
    return true;
  return is_complete_object_type(ty);
}

static Expr *sema_pointer_offset(Expr *ptr, Expr *offset, Token *tok) {
  if (!is_pointer_arithmetic_base(type_base(ptr->ty)))
    error_tok(tok, "invalid pointer arithmetic: incomplete "
                   "pointer type");
  if (!is_integer(offset->ty))
    error_tok(tok, "invalid pointer arithmetic: integer offset "
                   "required");
  return integer_promotion(offset);
}

static bool sema_pointer_arithmetic(BinaryExpr *node) {
  BinaryOp op = node->base.binary_op;
  bool lptr = is_pointer_type(node->lhs->ty);
  bool rptr = is_pointer_type(node->rhs->ty);
  if (!lptr && !rptr)
    return false;

  if (op == BO_ADD) {
    if (lptr && rptr)
      error_tok(node->base.tok,
                "invalid pointer arithmetic: cannot add two pointers");
    // Canonicalize `integer + pointer` to `pointer + integer`.
    if (!lptr) {
      Expr *tmp = node->lhs;
      node->lhs = node->rhs;
      node->rhs = tmp;
    }
    node->rhs = sema_pointer_offset(node->lhs, node->rhs, node->base.tok);
    node->base.ty = node->lhs->ty;
    return true;
  }

  // BO_SUB
  if (lptr && rptr) {
    Type *lb = type_base(node->lhs->ty);
    Type *rb = type_base(node->rhs->ty);
    if (!is_pointer_arithmetic_base(lb) || !is_pointer_arithmetic_base(rb))
      error_tok(node->base.tok,
                "invalid pointer subtraction: incomplete pointer type");
    if (!is_compatible_unqualified(lb, rb))
      error_tok(node->base.tok,
                "invalid pointer subtraction: incompatible pointer types");
    // Keep both pointer children; LLVM computes the signed byte difference.
    node->base.ty = ty_long;
    return true;
  }
  if (!lptr)
    error_tok(node->base.tok,
              "invalid pointer arithmetic: pointer must be left operand");
  node->rhs = sema_pointer_offset(node->lhs, node->rhs, node->base.tok);
  node->base.ty = node->lhs->ty;
  return true;
}

// Convert rhs to the operation type without wrapping the lhs lvalue.
static Type *sema_compound_arith_conv(Type *lhs_ty, Expr **rhs) {
  if (!is_flonum(lhs_ty) && !is_flonum((*rhs)->ty))
    *rhs = integer_promotion(*rhs);
  Type *ty = type_usual_arithmetic_conversion(lhs_ty, (*rhs)->ty);
  if (!is_same_type((*rhs)->ty, ty))
    *rhs = new_cast(*rhs, ty);
  return ty;
}

static void sema_compound_assign(CompoundAssignExpr *node) {
  BinaryExpr *bin = &node->base;
  sema_modifiable_lvalue(bin->lhs);
  bin->rhs = sema_value(bin->rhs);
  bin->base.ty = unqualified_type(bin->lhs->ty);
  Type *lhs_ty = bin->lhs->ty;
  Type *rhs_ty = bin->rhs->ty;

  switch (bin->base.binary_op) {
  case BO_ADD_ASSIGN:
  case BO_SUB_ASSIGN:
    if (is_pointer_type(lhs_ty)) {
      if (is_pointer_type(rhs_ty))
        error_tok(bin->base.tok, "invalid operands to compound assignment");
      bin->rhs = sema_pointer_offset(bin->lhs, bin->rhs, bin->base.tok);
      node->compute_ty = bin->base.ty;
      return;
    }
    if (is_pointer_type(rhs_ty))
      error_tok(bin->base.tok, "invalid operands to compound assignment");
    // fallthrough
  case BO_MUL_ASSIGN:
  case BO_DIV_ASSIGN:
    if (!is_numeric(lhs_ty) || !is_numeric(rhs_ty))
      error_tok(bin->base.tok, "invalid operands to compound assignment");
    Type *lhs_op_ty = is_integer(lhs_ty) ? integer_promoted_type(bin->lhs)
                                         : unqualified_type(lhs_ty);
    node->compute_ty = sema_compound_arith_conv(lhs_op_ty, &bin->rhs);
    return;
  case BO_MOD_ASSIGN:
  case BO_BITAND_ASSIGN:
  case BO_BITOR_ASSIGN:
  case BO_BITXOR_ASSIGN:
    if (!is_integer(lhs_ty) || !is_integer(rhs_ty))
      error_tok(bin->base.tok, "invalid operands to compound assignment");
    node->compute_ty =
        sema_compound_arith_conv(integer_promoted_type(bin->lhs), &bin->rhs);
    return;
  case BO_SHL_ASSIGN:
  case BO_SHR_ASSIGN:
    if (!is_integer(lhs_ty) || !is_integer(rhs_ty))
      error_tok(bin->base.tok, "invalid operands to compound assignment");
    // Shift count is promoted on its own; codegen aligns it to lhs width.
    bin->rhs = integer_promotion(bin->rhs);
    node->compute_ty = integer_promoted_type(bin->lhs);
    return;
  default:
    unreachable();
  }
}

static bool is_scalar_type(Type *ty) {
  return is_numeric(ty) || is_pointer_type(ty);
}

enum {
  ATOMIC_ORDER_RELAXED = 1u << 0,
  ATOMIC_ORDER_CONSUME = 1u << 1,
  ATOMIC_ORDER_ACQUIRE = 1u << 2,
  ATOMIC_ORDER_RELEASE = 1u << 3,
  ATOMIC_ORDER_ACQ_REL = 1u << 4,
  ATOMIC_ORDER_SEQ_CST = 1u << 5,
};

static const unsigned ATOMIC_LOAD_ORDER_MASK =
    ATOMIC_ORDER_RELAXED | ATOMIC_ORDER_CONSUME | ATOMIC_ORDER_ACQUIRE |
    ATOMIC_ORDER_SEQ_CST;
static const unsigned ATOMIC_STORE_ORDER_MASK =
    ATOMIC_ORDER_RELAXED | ATOMIC_ORDER_RELEASE | ATOMIC_ORDER_SEQ_CST;

static void sema_atomic_order(AtomicOrder *order) {
  if (!order->expr) {
    order->value = 5; // implicit seq_cst
    return;
  }
  order->expr = sema_value(order->expr);
  if (!is_integer(order->expr->ty))
    error_tok(order->expr->tok, "invalid memory order");
  int64_t value;
  EvalFailure failure = {};
  EvalStatus status = eval_ice(order->expr, &value, &failure);
  if (status == EVAL_OK) {
    if (value < 0 || value > 5)
      error_tok(order->expr->tok, "invalid memory order");
    order->value = (int)value;
    return;
  }
  if (status == EVAL_INVALID && failure.reason != EVAL_REASON_NONE)
    eval_error_reason(failure.node ? failure.node : order->expr,
                      failure.reason);
  order->value = -1;
}

static void check_atomic_order(AtomicOrder *order, unsigned allowed) {
  if (order->value >= 0 && !(allowed & (1u << order->value)))
    error_tok(order->expr->tok, "invalid memory order");
}

static void check_cas_orders(AtomicOrder *success, AtomicOrder *fail) {
  check_atomic_order(fail, ATOMIC_LOAD_ORDER_MASK);
  if (success->value >= 0 && fail->value >= 0 &&
      (fail->value > success->value ||
       (success->value == 3 && fail->value != 0)))
    error_tok(fail->expr->tok, "invalid memory order");
}

static Type *sema_atomic_target(Expr *addr, bool allow_const) {
  if (!is_pointer_type(addr->ty))
    error_tok(addr->tok, "pointer expected");
  Type *pointee = type_base(addr->ty);
  Type *storage = unwrap_atomic(pointee);
  if (!is_atomic_type(pointee) || !storage ||
      !is_complete_object_type(storage) ||
      (!allow_const && type_has_const(pointee)))
    error_tok(addr->tok, allow_const
                             ? "pointer to atomic object expected"
                             : "pointer to modifiable atomic object expected");
  if (!is_scalar_type(storage))
    error_tok(addr->tok, "invalid atomic object type");
  return storage;
}

Expr *sema_atomic_is_lock_free(Expr *arg, Token *tok) {
  arg = sema_value(arg);
  if (!is_pointer_type(arg->ty))
    error_tok(arg->tok, "pointer expected");
  Type *pointee = type_base(arg->ty);
  if (!is_atomic_type(pointee) || !is_complete_object_type(pointee))
    error_tok(arg->tok, "pointer to complete atomic type expected");

  // Unevaluated type query returning a _Bool constant.
  Type *storage = unwrap_atomic(pointee);
  bool lock_free = is_scalar_type(storage) && storage->kind != TY_LDOUBLE;
  if (lock_free) {
    int size = type_size(storage);
    lock_free = (size == 1 || size == 2 || size == 4 || size == 8) &&
                type_align(storage) >= size;
  }
  IntegerExpr *node = new_integer_expr(tok);
  node->base.ty = ty_bool;
  node->val = lock_free;
  sema_expr(&node->base);
  return &node->base;
}

static void sema_atomic_fetch(AtomicFetchExpr *node) {
  node->lhs = sema_value(node->lhs);
  node->rhs = sema_value(node->rhs);
  sema_atomic_order(&node->order);

  Type *storage = sema_atomic_target(node->lhs, false);

  bool is_pointer = storage->kind == TY_PTR;
  bool is_integer_storage = is_integer(storage) && storage->kind != TY_BOOL;
  BinaryOp op = node->base.binary_op;
  if (!is_integer_storage && !(is_pointer && (op == BO_ADD || op == BO_SUB)))
    error_tok(node->base.tok, "invalid atomic fetch operand type");

  node->base.ty = unqualified_type(storage);
  if (is_pointer) {
    if (!is_numeric(node->rhs->ty))
      error_tok(node->rhs->tok, "invalid atomic fetch pointer operand");
    if (!is_complete_object_type(storage->ptr.base))
      error_tok(node->base.tok,
                "invalid pointer arithmetic: incomplete pointer type");
    node->rhs = sema_assign_convert(ty_long, node->rhs);
  } else {
    if (!is_numeric(node->rhs->ty))
      error_tok(node->rhs->tok, "invalid atomic fetch operand");
    node->rhs = sema_assign_convert(node->base.ty, node->rhs);
  }
}

static void sema_atomic_load(AtomicLoadExpr *node) {
  node->lhs = sema_value(node->lhs);
  sema_atomic_order(&node->order);
  Type *storage = sema_atomic_target(node->lhs, true);
  check_atomic_order(&node->order, ATOMIC_LOAD_ORDER_MASK);
  node->base.ty = unqualified_type(storage);
}

static void sema_atomic_store(AtomicStoreExpr *node) {
  node->lhs = sema_value(node->lhs);
  node->rhs = sema_value(node->rhs);
  sema_atomic_order(&node->order);
  Type *storage = sema_atomic_target(node->lhs, false);
  check_atomic_order(&node->order, ATOMIC_STORE_ORDER_MASK);
  node->rhs = sema_assign_convert(unqualified_type(storage), node->rhs);
  node->base.ty = ty_void;
}

static void sema_atomic_fence(AtomicFenceExpr *node) {
  sema_atomic_order(&node->order);
  node->base.ty = ty_void;
}

static void sema_atomic_exchange(ExchExpr *node) {
  node->lhs = sema_value(node->lhs);
  node->rhs = sema_value(node->rhs);
  sema_atomic_order(&node->order);
  Type *storage = sema_atomic_target(node->lhs, false);
  Type *value_ty = unqualified_type(storage);
  node->rhs = sema_assign_convert(value_ty, node->rhs);
  node->base.ty = value_ty;
}

static void sema_atomic_cas(CasExpr *node) {
  node->cas_addr = sema_value(node->cas_addr);
  node->cas_old = sema_value(node->cas_old);
  node->cas_new = sema_value(node->cas_new);
  sema_atomic_order(&node->order);
  sema_atomic_order(&node->fail_order);
  Type *storage = sema_atomic_target(node->cas_addr, false);
  check_cas_orders(&node->order, &node->fail_order);

  if (!is_pointer_type(node->cas_old->ty))
    error_tok(node->cas_old->tok, "pointer expected");
  Type *old_pointee = type_base(node->cas_old->ty);
  Type *old_storage = unwrap_atomic(old_pointee);
  Type *value_ty = unqualified_type(storage);
  if (!old_pointee || !old_storage || is_atomic_type(old_pointee) ||
      !is_scalar_type(old_storage) || type_has_const(old_pointee) ||
      !is_compatible_unqualified(unqualified_type(old_storage), value_ty))
    error_tok(node->cas_old->tok,
              "invalid atomic compare-exchange expected type");
  node->cas_new = sema_assign_convert(value_ty, node->cas_new);
  node->base.ty = ty_bool;
}

static void sema_comparison(BinaryExpr *node) {
  node->lhs = sema_value(node->lhs);
  node->rhs = sema_value(node->rhs);
  node->base.ty = ty_int;
  BinaryOp op = node->base.binary_op;
  bool equality = op == BO_EQ || op == BO_NE;
  bool lptr = is_pointer_type(node->lhs->ty);
  bool rptr = is_pointer_type(node->rhs->ty);

  if (!lptr && !rptr) {
    if (!is_numeric(node->lhs->ty) || !is_numeric(node->rhs->ty))
      error_tok(node->base.tok, "invalid operands");
    sema_usual_arith_conv(&node->lhs, &node->rhs);
    return;
  }

  if (equality && lptr && is_null_pointer_constant(node->rhs)) {
    node->rhs = new_cast(node->rhs, node->lhs->ty);
    return;
  }
  if (equality && rptr && is_null_pointer_constant(node->lhs)) {
    node->lhs = new_cast(node->lhs, node->rhs->ty);
    return;
  }
  if (!lptr || !rptr)
    error_tok(node->base.tok, "invalid pointer comparison: pointer can only be "
                              "compared with pointer");

  Type *lb = type_base(node->lhs->ty);
  Type *rb = type_base(node->rhs->ty);
  // Equality also permits an object pointer paired with void *.
  if (equality && ((lb->kind == TY_VOID && is_object_type(rb)) ||
                   (rb->kind == TY_VOID && is_object_type(lb))))
    return;
  if (!is_compatible_unqualified(lb, rb))
    error_tok(node->base.tok,
              "invalid pointer comparison: incompatible pointer types");
  // Keep ordered comparisons of two void pointers for GNU compatibility.
  if (!equality && (unwrap_atomic(lb)->kind == TY_FUNC ||
                    unwrap_atomic(rb)->kind == TY_FUNC))
    error_tok(node->base.tok,
              "invalid pointer comparison: function pointer types");
}

static Expr *sema_cond_convert(Expr *expr, Type *ty) {
  if (is_same_type(expr->ty, ty))
    return expr;
  return new_cast(expr, ty);
}

static void sema_cond_convert_branches(CondExpr *node, Type *ty) {
  node->then = sema_cond_convert(node->then, ty);
  node->_else = sema_cond_convert(node->_else, ty);
  node->base.ty = ty;
}

static Type *strip_top_cvr(Type *ty) {
  switch (ty->kind) {
  case TY_ATOMIC: {
    Type *value = strip_top_cvr(ty->atomic.value);
    if (value == ty->atomic.value)
      return ty;
    Type *ret = copy_type(ty);
    ret->atomic.value = value;
    return ret;
  }
  case TY_ARRAY: {
    Type *elem = strip_top_cvr(ty->array.elem);
    if (elem == ty->array.elem)
      return ty;
    Type *ret = copy_type(ty);
    ret->array.elem = elem;
    return ret;
  }
  case TY_VLA: {
    Type *elem = strip_top_cvr(ty->vla.elem);
    if (elem == ty->vla.elem)
      return ty;
    Type *ret = copy_type(ty);
    ret->vla.elem = elem;
    return ret;
  }
  default:
    break;
  }
  if (!ty->quals)
    return ty;
  Type *ret = copy_type(ty);
  ret->quals = 0;
  return ret;
}

static void sema_cond_rules(CondExpr *node) {
  // C11 6.5.15p2: the first operand shall have scalar type.
  Type *cond_ty = node->cond->ty;
  if (!is_scalar_type(cond_ty))
    error_tok(node->cond->tok, "used %s type where scalar is required",
              unwrap_atomic(cond_ty)->kind == TY_STRUCT  ? "struct"
              : unwrap_atomic(cond_ty)->kind == TY_UNION ? "union"
              : unwrap_atomic(cond_ty)->kind == TY_ARRAY ? "array"
                                                         : "aggregate");

  Type *then_ty = node->then->ty;
  Type *else_ty = node->_else->ty;

  // C11 6.5.15p5: both void -> void.  Accept one-sided void as a
  // practical extension (void expression can appear on either branch
  // with a non-void counterpart; result is void).
  if (unwrap_atomic(then_ty)->kind == TY_VOID ||
      unwrap_atomic(else_ty)->kind == TY_VOID) {
    node->base.ty = ty_void;
    return;
  }

  // C11 6.5.15p5: compatible struct or union types.
  if (is_agg_type(then_ty) && is_agg_type(else_ty) &&
      is_compatible_unqualified(then_ty, else_ty)) {
    node->base.ty = unqualified_type(then_ty);
    return;
  }

  // C11 6.5.15p6: one pointer and one null pointer constant.
  if (is_pointer_type(then_ty) && is_null_pointer_constant(node->_else)) {
    sema_cond_convert_branches(node, unqualified_type(then_ty));
    return;
  }
  if (is_pointer_type(else_ty) && is_null_pointer_constant(node->then)) {
    sema_cond_convert_branches(node, unqualified_type(else_ty));
    return;
  }

  // C11 6.5.15p6: two pointer operands.
  if (is_pointer_type(then_ty) && is_pointer_type(else_ty)) {
    Type *t_base = unwrap_atomic(then_ty)->ptr.base;
    Type *e_base = unwrap_atomic(else_ty)->ptr.base;
    bool t_void = unwrap_atomic(t_base)->kind == TY_VOID;
    bool e_void = unwrap_atomic(e_base)->kind == TY_VOID;

    bool t_atomic = false, e_atomic = false;
    int t_quals = qualifier_mask(t_base, &t_atomic);
    int e_quals = qualifier_mask(e_base, &e_atomic);

    Type *base;
    if (t_void || e_void) {
      Type *other = t_void ? e_base : t_base;
      bool other_void = unwrap_atomic(other)->kind == TY_VOID;
      if (!other_void && !is_object_type(other))
        error_tok(node->base.tok,
                  "incompatible pointer types in conditional expression");
      base = ty_void;
    } else {
      Type *composite =
          composite_type(strip_top_cvr(t_base), strip_top_cvr(e_base));
      if (!composite)
        error_tok(node->base.tok,
                  "incompatible pointer types in conditional expression");
      base = composite;
    }

    base = qualify_type(base, t_quals | e_quals);
    sema_cond_convert_branches(node, pointer_to(base));
    return;
  }

  if (is_pointer_type(then_ty) || is_pointer_type(else_ty))
    error_tok(node->base.tok,
              "pointer/integer type mismatch in conditional expression");

  // C11 6.5.15p5: both arithmetic -> usual arithmetic conversions.
  if (is_numeric(then_ty) && is_numeric(else_ty)) {
    node->base.ty = sema_usual_arith_conv(&node->then, &node->_else);
    return;
  }

  error_tok(node->base.tok, "incompatible types in conditional expression");
}

static void sema_cond(CondExpr *node) {
  bool omitted_then = !node->then;
  node->cond = sema_value(node->cond);
  // GNU a ?: b deduces its type as a ? a : b, then keeps then NULL.
  node->then = omitted_then ? node->cond : sema_value(node->then);
  node->_else = sema_value(node->_else);
  sema_cond_rules(node);
  if (omitted_then)
    node->then = NULL;
}

static void sema_unary_arithmetic(UnaryExpr *node) {
  node->lhs = sema_value(node->lhs);
  switch (node->base.unary_op) {
  case UO_BITNOT:
    if (!is_integer(node->lhs->ty))
      error_tok(node->lhs->tok,
                "invalid argument type (non-integer) for ~ operation");
    node->lhs = integer_promotion(node->lhs);
    node->base.ty = node->lhs->ty;
    return;
  case UO_NEG:
    if (!is_numeric(node->lhs->ty))
      error_tok(node->lhs->tok, "invalid operand to unary -");
    node->lhs = integer_promotion(node->lhs);
    node->base.ty = node->lhs->ty;
    return;
  default:
    unreachable();
  }
}

static void sema_unary(UnaryExpr *node) {
  switch (node->base.unary_op) {
  case UO_NEG:
  case UO_BITNOT:
    sema_unary_arithmetic(node);
    return;
  case UO_NOT:
    node->lhs = sema_value(node->lhs);
    node->base.ty = ty_int;
    return;
  case UO_ADDR: {
    Expr *lhs = node->lhs;
    if (lhs->category != VC_LVALUE && lhs->category != VC_FUNCTION)
      error_tok(lhs->tok, "not an lvalue");
    node->base.ty = pointer_to(lhs->ty);
    return;
  }
  case UO_DEREF: {
    node->lhs = sema_value(node->lhs);
    Type *base = type_base(node->lhs->ty);
    if (!base)
      error_tok(node->base.tok, "invalid pointer dereference");
    if (unwrap_atomic(base)->kind == TY_VOID)
      error_tok(node->base.tok, "dereferencing a void pointer");
    node->base.ty = base;
    return;
  }
  case UO_POST_INC:
  case UO_POST_DEC:
    sema_modifiable_lvalue(node->lhs);
    if (is_pointer_type(node->lhs->ty) &&
        !is_pointer_arithmetic_base(type_base(node->lhs->ty)))
      error_tok(node->base.tok,
                "invalid pointer arithmetic: incomplete pointer type");
    node->base.ty = node->lhs->ty;
    return;
  default:
    unreachable();
  }
}

static void sema_binary_arithmetic(BinaryExpr *node) {
  node->lhs = sema_value(node->lhs);
  node->rhs = sema_value(node->rhs);
  switch (node->base.binary_op) {
  case BO_ADD:
  case BO_SUB:
    if (sema_pointer_arithmetic(node))
      return;
    // fallthrough
  case BO_MUL:
  case BO_DIV:
    if (!is_numeric(node->lhs->ty) || !is_numeric(node->rhs->ty))
      error_tok(node->base.tok, "invalid operands");
    node->base.ty = sema_usual_arith_conv(&node->lhs, &node->rhs);
    return;
  case BO_MOD:
  case BO_BITAND:
  case BO_BITOR:
  case BO_BITXOR:
    sema_integer_binary_check(node->lhs, node->rhs);
    node->base.ty = sema_usual_arith_conv(&node->lhs, &node->rhs);
    return;
  case BO_SHL:
  case BO_SHR:
    sema_integer_binary_check(node->lhs, node->rhs);
    node->lhs = integer_promotion(node->lhs);
    node->rhs = integer_promotion(node->rhs);
    node->base.ty = node->lhs->ty;
    return;
  default:
    unreachable();
  }
}

static void sema_assignment(BinaryExpr *node) {
  // Internal VLA slot stores the runtime base address, not a C assignment.
  if (node->lhs->kind == ND_VLA_PTR) {
    node->rhs = sema_value(node->rhs);
    node->base.ty = unqualified_type(node->lhs->ty);
    return;
  }
  sema_modifiable_lvalue(node->lhs);
  node->rhs = sema_assign_convert(node->lhs->ty, node->rhs);
  node->base.ty = unqualified_type(node->lhs->ty);
}

static void sema_comma(BinaryExpr *node) {
  node->lhs = sema_value(node->lhs);
  node->rhs = sema_value(node->rhs);
  node->base.ty = node->rhs->ty;
}

static void sema_binary(Expr *node) {
  if (is_compound_assign_op(node->binary_op)) {
    sema_compound_assign(as_compound_assign_expr(node));
    return;
  }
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
    sema_binary_arithmetic(binary);
    return;
  case BO_EQ:
  case BO_NE:
  case BO_LT:
  case BO_LE:
    sema_comparison(binary);
    return;
  case BO_LOGAND:
  case BO_LOGOR:
    binary->lhs = sema_value(binary->lhs);
    binary->rhs = sema_value(binary->rhs);
    binary->base.ty = ty_int;
    return;
  case BO_ASSIGN:
    sema_assignment(binary);
    return;
  case BO_COMMA:
    sema_comma(binary);
    return;
  default:
    unreachable();
  }
}

static ValueCategory sema_value_category(Expr *node) {
  switch (node->kind) {
  case ND_VAR: {
    VarExpr *var = as_var_expr(node);
    if (var->var && var->var->ty &&
        unwrap_atomic(var->var->ty)->kind == TY_FUNC)
      return VC_FUNCTION;
    return VC_LVALUE;
  }
  case ND_VLA_PTR:
    return VC_LVALUE;
  case ND_UNARY: {
    UnaryExpr *unary = as_unary_expr(node);
    if (unary->base.unary_op == UO_DEREF) {
      if (unary->base.ty && unwrap_atomic(unary->base.ty)->kind == TY_FUNC)
        return VC_FUNCTION;
      return VC_LVALUE;
    }
    return VC_RVALUE;
  }
  case ND_MEMBER: {
    MemberExpr *member = as_member_expr(node);
    if (member->lhs && member->lhs->category == VC_LVALUE)
      return VC_LVALUE;
    return VC_RVALUE;
  }
  case ND_STMT_EXPR: {
    StmtExpr *stmt_expr = as_stmt_expr(node);
    Stmt *stmt = stmt_expr->body;
    if (!stmt)
      return VC_NONE;
    while (stmt->next)
      stmt = stmt->next;
    if (stmt->kind == ND_EXPR_STMT) {
      Expr *expr = as_expr_stmt(stmt)->expr;
      if (expr)
        return expr->category;
    }
    return VC_NONE;
  }
  case ND__SEQ: {
    SeqExpr *seq = as_seq_expr(node);
    if (!seq->_seq || seq->_seq->len == 0)
      return VC_NONE;
    return seq->_seq->data[seq->_seq->len - 1]->category;
  }
  case ND_NULL_EXPR:
  case ND_MEMZERO:
    return VC_NONE;
  default:
    return VC_RVALUE;
  }
}

// Type a single expression node whose children are already typed. All parser
// construction paths call this once after attaching children, so semantics
// stay bottom-up without traversing unrelated statement fields.
void sema_expr(Expr *node) {
  if (!node)
    return;

  switch (node->kind) {
  case ND_NUM:
    if (!node->ty)
      unreachable();
    break;
  case ND_CAST:
  case ND_FUNCALL:
    break;
  case ND_VAR: {
    VarExpr *var = as_var_expr(node);
    var->base.ty = var->var->ty;
    break;
  }
  case ND_VLA_PTR: {
    VlaPtrExpr *var = as_vla_ptr_expr(node);
    var->base.ty = var->var->ty;
    break;
  }
  case ND_LABEL_VAL:
    node->ty = pointer_to(ty_void);
    break;
  case ND_BINARY:
    sema_binary(node);
    break;
  case ND_UNARY:
    sema_unary(as_unary_expr(node));
    break;
  case ND_COND:
    sema_cond(as_cond_expr(node));
    break;
  case ND_MEMBER: {
    MemberExpr *member = as_member_expr(node);
    Type *ty = member->member->ty;
    Type *base = member->lhs ? unwrap_atomic(member->lhs->ty) : NULL;
    int quals = base ? (base->quals & (QUAL_CONST | QUAL_VOLATILE)) : 0;
    member->base.ty = qualify_type(ty, quals);
    break;
  }
  case ND_STMT_EXPR: {
    StmtExpr *stmt_expr = as_stmt_expr(node);
    if (stmt_expr->body) {
      Stmt *stmt = stmt_expr->body;
      while (stmt->next)
        stmt = stmt->next;
      if (stmt->kind == ND_EXPR_STMT) {
        Expr *expr = as_expr_stmt(stmt)->expr;
        if (expr) {
          stmt_expr->base.ty = expr->ty;
          break;
        }
      }
    }
    stmt_expr->base.ty = ty_void;
    break;
  }
  case ND_CAS:
    sema_atomic_cas(as_cas_expr(node));
    break;
  case ND_EXCH:
    sema_atomic_exchange(as_exch_expr(node));
    break;
  case ND_ATOMIC_FETCH:
    sema_atomic_fetch(as_atomic_fetch_expr(node));
    break;
  case ND_ATOMIC_LOAD:
    sema_atomic_load(as_atomic_load_expr(node));
    break;
  case ND_ATOMIC_STORE:
    sema_atomic_store(as_atomic_store_expr(node));
    break;
  case ND_ATOMIC_FENCE:
    sema_atomic_fence(as_atomic_fence_expr(node));
    break;
  case ND_ALLOCA: {
    AllocaExpr *alloca = as_alloca_expr(node);
    alloca->lhs = sema_value(alloca->lhs);
    alloca->base.ty = pointer_to(ty_void);
    break;
  }
  case ND_EXPECT: {
    ExpectExpr *expect = as_expect_expr(node);
    expect->value = sema_assign_convert(ty_long, expect->value);
    expect->expected = sema_assign_convert(ty_long, expect->expected);
    expect->base.ty = ty_long;
    break;
  }
  case ND_VA_ARG: {
    VaArgExpr *va = as_va_arg_expr(node);
    Type *ty = node->ty ? unwrap_atomic(node->ty) : NULL;
    if (!is_complete_object_type(ty) || ty->kind == TY_ARRAY ||
        ty->kind == TY_VLA)
      error_tok(node->tok, "va_arg type must be a complete object type");
    va->lhs = sema_value(va->lhs);
    Type *ap_ty = va->lhs ? unwrap_atomic(va->lhs->ty) : NULL;
    Type *ap_base =
        ap_ty && ap_ty->kind == TY_PTR ? unwrap_atomic(ap_ty->ptr.base) : NULL;
    if (!is_va_list_struct(ap_base))
      error_tok(va->lhs ? va->lhs->tok : node->tok,
                "va_arg first argument must be va_list");
    break;
  }
  case ND_VA_START:
  case ND_VA_END:
  case ND_VA_COPY:
    node->ty = ty_void;
    break;
  case ND__SEQ: {
    SeqExpr *seq = as_seq_expr(node);
    seq->base.ty = ty_void;
    for (size_t idx = 0; idx < seq->_seq->len; idx++) {
      Expr *n = seq->_seq->data[idx];
      if (idx + 1 < seq->_seq->len)
        n = sema_value(n);
      seq->_seq->data[idx] = n;
      seq->base.ty = n->ty;
    }
    break;
  }
  case ND_NULL_EXPR:
  case ND_MEMZERO:
    break;
  default:
    unreachable();
  }

  node->category = sema_value_category(node);
}

// Compare converted case values in the promoted control type's domain.
static bool switch_value_less(Type *ty, uint64_t a, uint64_t b) {
  return is_unsigned(ty) ? a < b : (int64_t)a < (int64_t)b;
}

// Promote the switch control and normalize its labels to that same type.
static void sema_switch(SwitchStmt *stmt) {
  stmt->cond = sema_value(stmt->cond);
  if (!is_integer(stmt->cond->ty))
    error_tok(stmt->cond->tok, "switch quantity not an integer");
  stmt->cond = integer_promotion(stmt->cond);
  Type *ty = stmt->cond->ty;

  for (CaseStmt **link = &stmt->case_next; *link;) {
    CaseStmt *c = *link;
    c->begin = convert_int_constant(ty, c->begin);
    c->end = convert_int_constant(ty, c->end);
    if (switch_value_less(ty, c->end, c->begin)) {
      warn_tok(c->base.tok, "empty case range");
      // Remove only the dispatch edge. The body is reachable by fallthrough.
      *link = c->case_next;
      continue;
    }
    link = &c->case_next;
  }

  // Cases are in reverse source order, so c->case_next onward are earlier
  // labels.
  for (CaseStmt *c = stmt->case_next; c; c = c->case_next) {
    for (CaseStmt *prev = c->case_next; prev; prev = prev->case_next) {
      if (!switch_value_less(ty, c->end, prev->begin) &&
          !switch_value_less(ty, prev->end, c->begin)) {
        if (c->begin == c->end && prev->begin == prev->end)
          error_tok(c->base.tok, "duplicate case value");
        error_tok(c->base.tok, "overlapping case range");
      }
    }
  }
}

// Process only the expression fields owned by a statement node.
void sema_stmt(Stmt *node) {
  if (!node)
    return;
  switch (node->kind) {
  case ND_EXPR_STMT: {
    ExprStmt *stmt = as_expr_stmt(node);
    stmt->expr = sema_value(stmt->expr);
    break;
  }
  case ND_GOTO_EXPR: {
    GotoExprStmt *stmt = as_goto_expr_stmt(node);
    stmt->expr = sema_value(stmt->expr);
    break;
  }
  case ND_IF: {
    IfStmt *stmt = as_if_stmt(node);
    stmt->cond = sema_value(stmt->cond);
    break;
  }
  case ND_DO: {
    DoStmt *stmt = as_do_stmt(node);
    stmt->cond = sema_value(stmt->cond);
    break;
  }
  case ND_FOR: {
    ForStmt *stmt = as_for_stmt(node);
    stmt->cond = sema_value(stmt->cond);
    stmt->inc = sema_value(stmt->inc);
    break;
  }
  case ND_SWITCH: {
    SwitchStmt *stmt = as_switch_stmt(node);
    sema_switch(stmt);
    break;
  }
  default:
    break;
  }
}

// Initialization assignments are already converted and may target const
// objects.
void sema_init_assign(Expr *node) {
  BinaryExpr *binary = as_binary_expr(node);
  binary->base.ty = unqualified_type(binary->lhs->ty);
  binary->base.category = VC_RVALUE;
}

// Compound literals keep the right operand's array/lvalue type for outer uses.
void sema_comma_preserve(Expr *node) {
  BinaryExpr *binary = as_binary_expr(node);
  binary->base.ty = binary->rhs->ty;
  binary->base.category = binary->rhs->category;
}
