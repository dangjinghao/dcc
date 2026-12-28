#include "dcc.h"
#include <assert.h>
#include <stdalign.h>
#include <stdbool.h>
#include <stdlib.h>

// basic type

// Single source of truth for the x86-64 System V LP64 properties of basic
// types. Derived kinds keep zero entries and are never queried here.
typedef struct {
  Type ty;
  int size;
  int align;
  int rank;
  bool is_unsigned;
} BasicType;

#define BASIC_TYPE(k, sz, al, r, u)                                            \
  [k] = {                                                                      \
      .ty = {.kind = k}, .size = sz, .align = al, .rank = r, .is_unsigned = u}

static BasicType basic_types[TY_ATOMIC + 1] = {
    BASIC_TYPE(TY_VOID, 1, 1, 0, false),
    BASIC_TYPE(TY_BOOL, 1, 1, 1, true),
    BASIC_TYPE(TY_CHAR, 1, 1, 2, false),
    BASIC_TYPE(TY_SCHAR, 1, 1, 2, false),
    BASIC_TYPE(TY_UCHAR, 1, 1, 2, true),
    BASIC_TYPE(TY_SHORT, 2, 2, 3, false),
    BASIC_TYPE(TY_USHORT, 2, 2, 3, true),
    BASIC_TYPE(TY_INT, 4, 4, 4, false),
    BASIC_TYPE(TY_UINT, 4, 4, 4, true),
    BASIC_TYPE(TY_LONG, 8, 8, 5, false),
    BASIC_TYPE(TY_ULONG, 8, 8, 5, true),
    BASIC_TYPE(TY_LLONG, 8, 8, 6, false),
    BASIC_TYPE(TY_ULLONG, 8, 8, 6, true),
    BASIC_TYPE(TY_FLOAT, 4, 4, 0, false),
    BASIC_TYPE(TY_DOUBLE, 8, 8, 0, false),
    BASIC_TYPE(TY_LDOUBLE, 16, 16, 0, false),
    BASIC_TYPE(TY_ENUM, 4, 4, 4, false),
    // x86-64 System V LP64 pointer width, independent of the host.
    // is_unsigned still special-cases TY_PTR to preserve backend behavior.
    BASIC_TYPE(TY_PTR, 8, 8, 0, false),
};

#undef BASIC_TYPE

// Singleton storage for basic types; the exported ty_* pointers keep the
// existing interface.
Type *ty_void = &basic_types[TY_VOID].ty;
Type *ty_bool = &basic_types[TY_BOOL].ty;

Type *ty_char = &basic_types[TY_CHAR].ty;
Type *ty_schar = &basic_types[TY_SCHAR].ty;
Type *ty_uchar = &basic_types[TY_UCHAR].ty;

Type *ty_short = &basic_types[TY_SHORT].ty;
Type *ty_ushort = &basic_types[TY_USHORT].ty;
Type *ty_int = &basic_types[TY_INT].ty;
Type *ty_uint = &basic_types[TY_UINT].ty;
Type *ty_long = &basic_types[TY_LONG].ty;
Type *ty_ulong = &basic_types[TY_ULONG].ty;
Type *ty_llong = &basic_types[TY_LLONG].ty;
Type *ty_ullong = &basic_types[TY_ULLONG].ty;

Type *ty_float = &basic_types[TY_FLOAT].ty;
Type *ty_double = &basic_types[TY_DOUBLE].ty;
Type *ty_ldouble = &basic_types[TY_LDOUBLE].ty;

static Type *new_type(TypeKind kind) {
  Type *ty = calloc(1, sizeof(Type));
  ty->kind = kind;
  if (kind == TY_STRUCT || kind == TY_UNION) {
    ty->record = calloc(1, sizeof(Record));
    ty->record->align = alignof(struct {});
  } else if (kind == TY_ENUM) {
    ty->enumeration = calloc(1, sizeof(EnumType));
  }
  return ty;
}

bool is_atomic_type(Type *ty) { return ty && ty->kind == TY_ATOMIC; }

Type *unwrap_atomic(Type *ty) {
  while (ty && ty->kind == TY_ATOMIC)
    ty = ty->atomic.value;
  return ty;
}

Type *type_base(Type *ty) {
  ty = unwrap_atomic(ty);
  if (!ty)
    return NULL;
  switch (ty->kind) {
  case TY_PTR:
    return ty->ptr.base;
  case TY_ARRAY:
    return ty->array.elem;
  case TY_VLA:
    return ty->vla.elem;
  default:
    return NULL;
  }
}

bool is_integer(Type *ty) {
  ty = unwrap_atomic(ty);
  return ty && basic_types[ty->kind].rank > 0;
}

bool is_unsigned(Type *ty) {
  ty = unwrap_atomic(ty);
  if (ty->kind == TY_PTR)
    return true; // preserve the previous unsigned pointer backend behavior
  return basic_types[ty->kind].is_unsigned;
}

bool is_flonum(Type *ty) {
  ty = unwrap_atomic(ty);
  return ty->kind == TY_FLOAT || ty->kind == TY_DOUBLE ||
         ty->kind == TY_LDOUBLE;
}

bool is_numeric(Type *ty) { return is_integer(ty) || is_flonum(ty); }
static bool is_arithmetic(Type *ty) { return is_numeric(ty); }
static bool is_scalar(Type *ty) {
  if (is_arithmetic(ty))
    return true;
  ty = unwrap_atomic(ty);
  return ty && ty->kind == TY_PTR;
}

bool is_agg_type(Type *ty) {
  ty = unwrap_atomic(ty);
  return ty && (ty->kind == TY_STRUCT || ty->kind == TY_UNION);
};

bool is_large_agg_type(Type *ty) {
  if (!is_agg_type(ty))
    return false;
  return type_size(ty) > 16;
}

static Type *enum_integer_type(Type *ty) {
  return ty->enumeration && ty->enumeration->integer_ty
             ? ty->enumeration->integer_ty
             : ty_int;
}

int type_size(Type *ty) {
  switch (ty->kind) {
  case TY_ENUM:
    return type_size(enum_integer_type(ty));
  case TY_FUNC:
    return 1;
  case TY_ARRAY: {
    if (ty->array.len < 0)
      return -1;
    int elem = type_size(ty->array.elem);
    if (elem < 0)
      return -1;
    return elem * ty->array.len;
  }
  case TY_VLA:
    return -1;
  case TY_STRUCT:
  case TY_UNION:
    return ty->record->size;
  case TY_ATOMIC:
    return type_size(ty->atomic.value);
  default:
    return basic_types[ty->kind].size;
  }
}

int type_align(Type *ty) {
  if (ty->align_override)
    return ty->align_override;
  if (ty->kind == TY_STRUCT || ty->kind == TY_UNION)
    return ty->record->align;
  switch (ty->kind) {
  case TY_ENUM:
    return type_align(enum_integer_type(ty));
  case TY_FUNC:
    return 1;
  case TY_ARRAY:
    return type_align(ty->array.elem);
  case TY_VLA:
    return type_align(ty->vla.elem);
  case TY_ATOMIC:
    return type_align(ty->atomic.value);
  default:
    return basic_types[ty->kind].align;
  }
}

void type_set_align(Type *ty, int align) {
  if (ty->kind == TY_STRUCT || ty->kind == TY_UNION)
    ty->record->align = align;
  else
    ty->align_override = align;
}

Type *unqualified_type(Type *ty) {
  ty = unwrap_atomic(ty);
  if (!ty->quals)
    return ty;
  Type *ret = copy_type(ty);
  ret->quals = 0;
  return ret;
}

/* Integer promotion and conversion rank helpers (C11 6.3.1.1). */
static int type_rank(Type *ty) {
  return basic_types[unwrap_atomic(ty)->kind].rank;
}

static Type *type_integer_promotion(Type *ty) {
  ty = unqualified_type(ty);
  if (ty->kind == TY_ENUM)
    return enum_integer_type(ty);
  if (is_integer(ty) && type_rank(ty) < type_rank(ty_int))
    return ty_int;
  return ty;
}

static Record *canonical_record(Record *record) {
  while (record && record->origin)
    record = record->origin;
  return record;
}

static int top_quals(Type *ty) {
  return ty->kind == TY_ATOMIC ? ty->atomic.value->quals : ty->quals;
}

static bool is_array_like(Type *ty) {
  return ty->kind == TY_ARRAY || ty->kind == TY_VLA;
}

typedef enum TypeComparison {
  TYPE_SAME,
  TYPE_COMPATIBLE,
  TYPE_UNQUALIFIED,
} TypeComparison;

static bool compare_type_impl(Type *t1, Type *t2, TypeComparison mode);

static bool compare_arrays(Type *t1, Type *t2, TypeComparison mode) {
  Type *e1 = t1->kind == TY_ARRAY ? t1->array.elem : t1->vla.elem;
  Type *e2 = t2->kind == TY_ARRAY ? t2->array.elem : t2->vla.elem;
  if (t1->kind == TY_ARRAY && t2->kind == TY_ARRAY && t1->array.len >= 0 &&
      t2->array.len >= 0 && t1->array.len != t2->array.len)
    return false;
  return compare_type_impl(e1, e2, mode);
}

// One recursive comparison for strict identity and C11 compatibility.
static bool compare_type_impl(Type *t1, Type *t2, TypeComparison mode) {
  if (t1 == t2)
    return true;
  if (!t1 || !t2)
    return false;

  if (mode == TYPE_SAME) {
    if (t1->quals != t2->quals)
      return false;
  } else if (mode == TYPE_UNQUALIFIED) {
    t1 = unwrap_atomic(t1);
    t2 = unwrap_atomic(t2);
    if (t1 == t2)
      return true;
  } else if (top_quals(t1) != top_quals(t2)) {
    return false;
  }

  if (mode != TYPE_SAME) {
    if (t1->kind == TY_ATOMIC || t2->kind == TY_ATOMIC) {
      if (t1->kind != TY_ATOMIC || t2->kind != TY_ATOMIC)
        return false;
      // The wrapped type already contributes the atomic type's top-level
      // qualifiers.
      return compare_type_impl(t1->atomic.value, t2->atomic.value,
                               TYPE_UNQUALIFIED);
    }
    if (t1->kind != t2->kind) {
      if (is_array_like(t1) && is_array_like(t2))
        return compare_arrays(t1, t2, mode);
      if (t1->kind == TY_ENUM)
        return compare_type_impl(enum_integer_type(t1), t2, TYPE_UNQUALIFIED);
      if (t2->kind == TY_ENUM)
        return compare_type_impl(t1, enum_integer_type(t2), TYPE_UNQUALIFIED);
      return false;
    }
  } else if (t1->kind != t2->kind) {
    return false;
  }

  switch (t1->kind) {
  case TY_VOID:
  case TY_BOOL:
  case TY_CHAR:
  case TY_SCHAR:
  case TY_UCHAR:
  case TY_SHORT:
  case TY_USHORT:
  case TY_INT:
  case TY_UINT:
  case TY_LONG:
  case TY_ULONG:
  case TY_LLONG:
  case TY_ULLONG:
  case TY_FLOAT:
  case TY_DOUBLE:
  case TY_LDOUBLE:
    return true;
  case TY_PTR:
    return compare_type_impl(t1->ptr.base, t2->ptr.base,
                             mode == TYPE_SAME ? TYPE_SAME : TYPE_COMPATIBLE);
  case TY_FUNC: {
    TypeComparison nested = mode == TYPE_SAME ? TYPE_SAME : TYPE_COMPATIBLE;
    if (!compare_type_impl(t1->func.ret, t2->func.ret, nested))
      return false;
    if (t1->func.kind != t2->func.kind) {
      if (mode == TYPE_SAME ||
          (t1->func.kind != FUNC_NO_PROTO && t2->func.kind != FUNC_NO_PROTO))
        return false;
      // A prototype is compatible with no prototype only when non-variadic
      // and all parameters survive default argument promotion.
      Type *proto = t1->func.kind == FUNC_NO_PROTO ? t2 : t1;
      if (proto->func.kind == FUNC_VARIADIC)
        return false;
      for (int i = 0; i < proto->func.count; i++) {
        Type *param = unqualified_type(proto->func.params[i]);
        Type *promoted = type_integer_promotion(param);
        if (param->kind == TY_FLOAT ||
            !compare_type_impl(param, promoted, TYPE_COMPATIBLE))
          return false;
      }
      return true;
    }
    if (t1->func.count != t2->func.count)
      return false;
    TypeComparison param_mode =
        mode == TYPE_SAME ? TYPE_SAME : TYPE_UNQUALIFIED;
    for (int i = 0; i < t1->func.count; i++) {
      // Parameter top-level qualifiers do not affect function compatibility.
      if (!compare_type_impl(t1->func.params[i], t2->func.params[i],
                             param_mode))
        return false;
    }
    return true;
  }
  case TY_ARRAY:
  case TY_VLA:
    if (mode == TYPE_SAME) {
      if (t1->kind == TY_ARRAY) {
        if (t1->array.len != t2->array.len)
          return false;
        return compare_type_impl(t1->array.elem, t2->array.elem, TYPE_SAME);
      }
      if (t1->vla.len != t2->vla.len)
        return false;
      return compare_type_impl(t1->vla.elem, t2->vla.elem, TYPE_SAME);
    }
    return compare_arrays(t1, t2, mode);
  case TY_ATOMIC:
    return compare_type_impl(t1->atomic.value, t2->atomic.value,
                             mode == TYPE_SAME ? TYPE_SAME : TYPE_UNQUALIFIED);
  case TY_ENUM:
    return t1->enumeration == t2->enumeration;
  case TY_STRUCT:
  case TY_UNION:
    return canonical_record(t1->record) == canonical_record(t2->record);
  default:
    break;
  }
  return false;
}

bool is_same_type(Type *a, Type *b) {
  return compare_type_impl(a, b, TYPE_SAME);
}

// used in generic_selection and ordinary compatibility checks
bool is_compatible(Type *t1, Type *t2) {
  return compare_type_impl(t1, t2, TYPE_COMPATIBLE);
}

// __builtin_types_compatible_p ignores top-level qualifiers (including
// _Atomic), while nested qualifiers remain strict.
bool is_compatible_unqualified(Type *t1, Type *t2) {
  return compare_type_impl(t1, t2, TYPE_UNQUALIFIED);
}

Type *copy_type(Type *ty) {
  Type *ret = calloc(1, sizeof(Type));
  *ret = *ty;
  return ret;
}

Type *qualify_type(Type *ty, int quals) {
  if (!quals)
    return ty;
  switch (ty->kind) {
  case TY_ATOMIC: {
    Type *value = qualify_type(ty->atomic.value, quals);
    if (value == ty->atomic.value)
      return ty;
    Type *ret = copy_type(ty);
    ret->atomic.value = value;
    return ret;
  }
  case TY_ARRAY: {
    Type *elem = qualify_type(ty->array.elem, quals);
    if (elem == ty->array.elem)
      return ty;
    Type *ret = copy_type(ty);
    ret->array.elem = elem;
    return ret;
  }
  case TY_VLA: {
    Type *elem = qualify_type(ty->vla.elem, quals);
    if (elem == ty->vla.elem)
      return ty;
    Type *ret = copy_type(ty);
    ret->vla.elem = elem;
    return ret;
  }
  default:
    break;
  }
  if ((ty->quals & quals) == quals)
    return ty;
  Type *ret = copy_type(ty);
  ret->quals |= quals;
  return ret;
}

static int array_rank(Type *ty) {
  if (ty->kind == TY_ARRAY && ty->array.len >= 0)
    return 2;
  if (ty->kind == TY_VLA)
    return 1;
  return 0;
}

// Merge two compatible types. Compatibility must be checked by the caller.
static Type *composite_impl(Type *a, Type *b) {
  if (a == b)
    return a;

  if (a->kind == TY_ATOMIC) {
    Type *inner = composite_impl(a->atomic.value, unwrap_atomic(b));
    if (inner == a->atomic.value)
      return a;
    Type *ret = copy_type(a);
    ret->atomic.value = inner;
    return ret;
  }
  if (b->kind == TY_ATOMIC)
    return composite_impl(a, unwrap_atomic(b));

  if (a->kind == TY_ENUM || b->kind == TY_ENUM) {
    if (a->kind == TY_ENUM)
      return a;
    Type *ret = copy_type(a);
    ret->kind = TY_ENUM;
    ret->enumeration = b->enumeration;
    return ret;
  }

  if (is_array_like(a) || is_array_like(b)) {
    Type *a_elem = a->kind == TY_ARRAY ? a->array.elem : a->vla.elem;
    Type *b_elem = b->kind == TY_ARRAY ? b->array.elem : b->vla.elem;
    Type *elem = composite_impl(a_elem, b_elem);
    // Constant length beats VLA, which beats an unknown length.
    Type *tmpl = array_rank(a) >= array_rank(b) ? a : b;
    if (tmpl == a && elem == a_elem)
      return a;
    Type *ret = copy_type(tmpl);
    ret->quals = a->quals;
    ret->align_override = a->align_override;
    if (tmpl->kind == TY_ARRAY)
      ret->array.elem = elem;
    else
      ret->vla.elem = elem;
    return ret;
  }

  switch (a->kind) {
  case TY_PTR: {
    Type *base = composite_impl(a->ptr.base, b->ptr.base);
    if (base == a->ptr.base)
      return a;
    Type *ret = copy_type(a);
    ret->ptr.base = base;
    return ret;
  }
  case TY_FUNC: {
    bool a_proto = a->func.kind != FUNC_NO_PROTO;
    bool b_proto = b->func.kind != FUNC_NO_PROTO;
    Type *tmpl = !a_proto && b_proto ? b : a;
    Type *ret_ty = composite_impl(a->func.ret, b->func.ret);
    Type **params = tmpl->func.params;
    int count = tmpl->func.count;
    bool copied = false;

    if (a_proto && b_proto) {
      for (int i = 0; i < count; i++) {
        Type *param = composite_impl(a->func.params[i], b->func.params[i]);
        if (!copied && param != a->func.params[i]) {
          params = calloc(count, sizeof(Type *));
          for (int j = 0; j < count; j++)
            params[j] = a->func.params[j];
          copied = true;
        }
        if (copied)
          params[i] = param;
      }
    }

    if (tmpl == a && ret_ty == a->func.ret && params == a->func.params)
      return a;
    Type *ret = copy_type(a);
    ret->func.ret = ret_ty;
    ret->func.params = params;
    ret->func.count = count;
    ret->func.kind = tmpl->func.kind;
    return ret;
  }
  default:
    return a;
  }
}

Type *composite_type(Type *a, Type *b) {
  if (!a || !b || !is_compatible(a, b))
    return NULL;
  return composite_impl(a, b);
}

Type *atomic_of(Type *base) {
  Type *ty = new_type(TY_ATOMIC);
  ty->atomic.value = base;
  return ty;
}

Type *pointer_to(Type *base) {
  Type *ty = new_type(TY_PTR);
  ty->ptr.base = base;
  return ty;
}

Type *func_type(Type *ret_ty, Type **params, int param_count,
                FuncKind func_kind) {
  Type *ty = new_type(TY_FUNC);
  ty->func.ret = ret_ty;
  ty->func.params = params;
  ty->func.count = param_count;
  ty->func.kind = func_kind;
  return ty;
}

Type *array_of(Type *base, int len) {
  Type *ty = new_type(TY_ARRAY);
  ty->array.elem = base;
  ty->array.len = len;
  return ty;
}

Type *vla_of(Type *base, Node *len) {
  Type *ty = new_type(TY_VLA);
  ty->vla.elem = base;
  ty->vla.len = len;
  return ty;
}

Type *enum_type(void) {
  // Treat enum as int (simplified; standard allows larger underlying types)
  return new_type(TY_ENUM);
}

Type *struct_type(void) { return new_type(TY_STRUCT); }

Type *struct_full_type2(size_t nmem, Type **members, int *members_attr_align) {
  Type *ty = struct_type();
  Member head = {};
  Member *cur = &head;
  for (size_t i = 0; i < nmem; i++) {
    Type *basety = members[i];
    Member *mem = calloc(1, sizeof(Member));
    mem->ty = basety;
    mem->idx = i;
    if (members_attr_align && members_attr_align[i]) {
      mem->align = members_attr_align[i];
    } else {
      mem->align = type_align(mem->ty);
    }
    cur = cur->next = mem;
  }
  ty->record->members = head.next;
  ty->record->state = RECORD_COMPLETE;
  return ty;
}

Type *struct_full_type(size_t nmem, Type **members) {
  return struct_full_type2(nmem, members, NULL);
}

/* --------------------------------------------------------------------------
   Integer promotions and usual arithmetic conversions (C11 6.3.1.8)
   -------------------------------------------------------------------------- */

static Type *unsigned_type_for(Type *ty) {
  switch (ty->kind) {
  case TY_CHAR:
  case TY_SCHAR:
  case TY_UCHAR:
    return ty_uchar;
  case TY_SHORT:
  case TY_USHORT:
    return ty_ushort;
  case TY_INT:
  case TY_UINT:
  case TY_ENUM:
    return ty_uint;
  case TY_LONG:
  case TY_ULONG:
    return ty_ulong;
  case TY_LLONG:
  case TY_ULLONG:
    return ty_ullong;
  default:
    unreachable();
    return ty_uint;
  }
}

static Type *type_usual_arithmetic_conversion(Type *t1, Type *t2) {
  t1 = unqualified_type(t1);
  t2 = unqualified_type(t2);

  if (t1->kind == TY_PTR || t2->kind == TY_PTR) {
    return ty_ulong;
  }
  assert(t1->kind != TY_FUNC && t2->kind != TY_FUNC);

  t1 = type_integer_promotion(t1);
  t2 = type_integer_promotion(t2);

  if (t1 == t2)
    return t1;

  // If either operand is floating-point
  if (is_flonum(t1) || is_flonum(t2)) {
    if (t1->kind == TY_LDOUBLE || t2->kind == TY_LDOUBLE)
      return ty_ldouble;
    if (t1->kind == TY_DOUBLE || t2->kind == TY_DOUBLE)
      return ty_double;
    return ty_float;
  }

  // Both operands are now integers.
  int r1 = type_rank(t1), r2 = type_rank(t2);
  bool u1 = is_unsigned(t1), u2 = is_unsigned(t2);

  if (u1 == u2)
    return r1 >= r2 ? t1 : t2;

  Type *unsigned_ty = u1 ? t1 : t2;
  Type *signed_ty = u1 ? t2 : t1;
  if (type_rank(unsigned_ty) >= type_rank(signed_ty))
    return unsigned_ty;

  // The signed type has higher rank. It wins only when it can represent all
  // values of the unsigned type; on LP64 long long and unsigned long have
  // equal width, so their mixed result is unsigned long long.
  if (basic_types[signed_ty->kind].size > basic_types[unsigned_ty->kind].size)
    return signed_ty;
  return unsigned_type_for(signed_ty);
}

Node *integer_promotion(Node *n) {
  Type *promoted = type_integer_promotion(n->ty);
  if (promoted != n->ty)
    return new_cast(n, promoted);
  return n;
}

static Type *usual_arith_conv(Node **lhs, Node **rhs) {
  Type *ty = type_usual_arithmetic_conversion((*lhs)->ty, (*rhs)->ty);
  *lhs = new_cast(*lhs, ty);
  *rhs = new_cast(*rhs, ty);
  return ty;
}

static void integer_binary_operator_type_check(Node *lhs, Node *rhs) {
  if (!is_integer(rhs->ty) || !is_integer(lhs->ty)) {
    // is it possible to use their parent node to locate?
    error_tok((!is_integer(rhs->ty)) ? rhs->tok : lhs->tok,
              "invalid operands to this operand");
  }
}

Type *type_decay(Type *ty) {
  if (!ty)
    return NULL;
  if (ty->kind == TY_ARRAY || ty->kind == TY_VLA) {
    Type *elem = ty->kind == TY_ARRAY ? ty->array.elem : ty->vla.elem;
    Type *nt = pointer_to(elem);
    if (ty->quals)
      nt = qualify_type(nt, ty->quals);
    return nt;
  }
  if (ty->kind == TY_FUNC)
    return pointer_to(ty);
  return ty;
}

static bool is_null_pointer_constant(Node *node) {
  if (node->kind == ND_NUM)
    return node->val == 0;
  if (node->kind == ND_CAST)
    return is_null_pointer_constant(node->lhs);
  return false;
}

static bool is_pointer_type(Type *ty) {
  ty = unwrap_atomic(ty);
  return ty && ty->kind == TY_PTR;
}

static int type_top_cvr(Type *ty) {
  while (ty->kind == TY_ATOMIC || ty->kind == TY_ARRAY || ty->kind == TY_VLA) {
    if (ty->kind == TY_ATOMIC)
      ty = ty->atomic.value;
    else if (ty->kind == TY_ARRAY)
      ty = ty->array.elem;
    else
      ty = ty->vla.elem;
  }
  return ty->quals;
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

static void add_type2(Node *node) {
  if (!node || node->ty)
    return;

  add_type(node->lhs);
  add_type(node->rhs);
  add_type(node->cond);
  add_type(node->then);
  add_type(node->_else);
  add_type(node->init);
  add_type(node->inc);

  for (Node *n = node->body; n; n = n->next)
    add_type(n);
  for (Node *n = node->args; n; n = n->next)
    add_type(n);

  switch (node->kind) {
  case ND_NUM:
    unreachable();
    return;
  case ND_ADD:
  case ND_SUB: {
    node->lhs = sema_value(node->lhs);
    node->rhs = sema_value(node->rhs);
    // operation has been canonicalized and pointer will always in the lhs
    // ptr - ptr has been extracted in frontend
    if (type_base(node->lhs->ty)) {
      node->rhs = new_cast(node->rhs, type_integer_promotion(node->rhs->ty));
      node->ty = node->lhs->ty;
      return;
    }
    node->ty = usual_arith_conv(&node->lhs, &node->rhs);
    return;
  }
  case ND_MUL:
  case ND_DIV: {
    node->lhs = sema_value(node->lhs);
    node->rhs = sema_value(node->rhs);
    node->ty = usual_arith_conv(&node->lhs, &node->rhs);
    return;
  }
  // integer-only binary operation
  case ND_MOD:
  case ND_BITAND:
  case ND_BITOR:
  case ND_BITXOR: {
    node->lhs = sema_value(node->lhs);
    node->rhs = sema_value(node->rhs);
    integer_binary_operator_type_check(node->lhs, node->rhs);
    node->ty = usual_arith_conv(&node->lhs, &node->rhs);
    return;
  }
  // integer-only unary operation
  case ND_BITNOT: {
    node->lhs = sema_value(node->lhs);
    if (!is_integer(node->lhs->ty)) {
      error_tok(node->lhs->tok,
                "Invalid argument type (non-interger) for ~ operation");
    }
    node->lhs = integer_promotion(node->lhs);
    node->ty = node->lhs->ty;
    return;
  }
  // based on lhs type
  case ND_SHL:
  case ND_SHR: {
    node->lhs = sema_value(node->lhs);
    node->rhs = sema_value(node->rhs);
    integer_binary_operator_type_check(node->lhs, node->rhs);
    node->lhs = integer_promotion(node->lhs);
    node->rhs = integer_promotion(node->rhs);
    node->ty = node->lhs->ty;
    return;
  }
  // arithmetic unary operation
  case ND_NEG: {
    node->lhs = sema_value(node->lhs);
    node->lhs = integer_promotion(node->lhs);
    node->ty = node->lhs->ty;
    return;
  }
  case ND_SWITCH:
    // now we just use long
    // because now the case value is stored in long type
    node->cond = new_cast(node->cond, ty_long);
    return;
  case ND_SA_ADD:
  case ND_SA_SUB: {
    if (type_base(node->lhs->ty)) {
      if (unwrap_atomic(node->lhs->ty)->kind == TY_ARRAY)
        error_tok(node->lhs->tok, "not an lvalue");
      node->rhs = sema_value(node->rhs);
      node->ty = node->lhs->ty;
      return;
    }
    // fallthrough for normal type
  }
  case ND_ASSIGN:
  case ND_SA_MUL:
  case ND_SA_DIV:
  case ND_SA_MOD:
  case ND_SA_BITAND:
  case ND_SA_BITOR:
  case ND_SA_BITXOR:
  case ND_SA_SHL:
  case ND_SA_SHR:
    if (unwrap_atomic(node->rhs->ty)->kind == TY_VOID)
      error_tok(node->tok, "assign variable with incomplete type: void");
    if (unwrap_atomic(node->lhs->ty)->kind == TY_ARRAY)
      error_tok(node->lhs->tok, "not an lvalue");
    // VLA declaration needs this so we should not check node->lhs->ty->kind ==
    // TY_VLA
    // TODO: but why TY_VLA need this?
    // For struct assignment, we should eventually check type
    // compatibility and insert memcpy. For now we leave the cast insertion only
    // for non-struct types.
    if (unwrap_atomic(node->lhs->ty)->kind != TY_STRUCT)
      node->rhs = new_cast(node->rhs, node->lhs->ty);
    else
      node->rhs = sema_value(node->rhs);
    node->ty = node->lhs->ty;
    return;
  // compare binary operation (always return int)
  case ND_EQ:
  case ND_NE:
  case ND_LT:
  case ND_LE: {
    node->lhs = sema_value(node->lhs);
    node->rhs = sema_value(node->rhs);
    usual_arith_conv(&node->lhs, &node->rhs);
    node->ty = ty_int;
    return;
  }
  // logic operation (always return int)
  case ND_NOT:
  case ND_LOGOR:
  case ND_LOGAND:
    node->lhs = sema_value(node->lhs);
    node->rhs = sema_value(node->rhs);
    node->ty = ty_int;
    return;
  case ND_VAR:
  case ND_VLA_PTR:
    node->ty = node->var->ty;
    return;
  case ND_COND: {
    node->cond = sema_value(node->cond);
    node->then = sema_value(node->then);
    node->_else = sema_value(node->_else);
    // C11 6.5.15p2: the first operand shall have scalar type
    if (!is_scalar(node->cond->ty))
      error_tok(node->cond->tok, "used %s type where scalar is required",
                node->cond->ty->kind == TY_STRUCT  ? "struct"
                : node->cond->ty->kind == TY_UNION ? "union"
                : node->cond->ty->kind == TY_ARRAY ? "array"
                                                   : "aggregate");

    // C11 6.5.15p5: both void -> void.  Accept one-sided void as a
    // practical extension (void expression can appear on either branch
    // with a non-void counterpart; result is void).
    if (unwrap_atomic(node->then->ty)->kind == TY_VOID ||
        unwrap_atomic(node->_else->ty)->kind == TY_VOID) {
      node->ty = ty_void;
    }
    // C11 6.5.15p5: both struct or union of the same type
    else if (is_agg_type(node->then->ty) &&
             is_same_type(node->then->ty, node->_else->ty)) {
      node->ty = node->then->ty;
    }
    // C11 6.5.15p6: one operand is a pointer, the other is a null pointer
    // constant. Only applies when the other operand is actually a pointer.
    else if (is_null_pointer_constant(node->_else) &&
             is_pointer_type(node->then->ty)) {
      node->_else = new_cast(node->_else, node->then->ty);
      node->ty = node->then->ty;
    } else if (is_null_pointer_constant(node->then) &&
               is_pointer_type(node->_else->ty)) {
      node->then = new_cast(node->then, node->_else->ty);
      node->ty = node->_else->ty;
    }
    // C11 6.5.15p6: both operands are pointers
    else if (is_pointer_type(node->then->ty) &&
             is_pointer_type(node->_else->ty)) {
      Type *t_base = unwrap_atomic(node->then->ty)->ptr.base;
      Type *e_base = unwrap_atomic(node->_else->ty)->ptr.base;
      bool t_void = unwrap_atomic(t_base)->kind == TY_VOID;
      bool e_void = unwrap_atomic(e_base)->kind == TY_VOID;
      int quals = type_top_cvr(t_base) | type_top_cvr(e_base);

      if (t_void || e_void) {
        // One is void* -> result is void* with merged qualifiers.
        node->ty = pointer_to(qualify_type(ty_void, quals));
      } else {
        Type *composite =
            composite_type(strip_top_cvr(t_base), strip_top_cvr(e_base));
        if (!composite)
          error_tok(node->tok,
                    "incompatible pointer types in conditional expression");
        node->ty = pointer_to(qualify_type(composite, quals));
      }
    }
    // C11 6.5.15p6: neither arithmetic, struct, void, pointer, nor NULL
    else if (is_pointer_type(node->then->ty) ||
             is_pointer_type(node->_else->ty)) {
      error_tok(node->tok,
                "pointer/integer type mismatch in conditional expression");
    }
    // C11 6.5.15p5: both have arithmetic type -> usual arithmetic conversions
    else if (is_arithmetic(node->then->ty) && is_arithmetic(node->_else->ty)) {
      node->ty = usual_arith_conv(&node->then, &node->_else);
    } else {
      // Constraint violation: incompatible or unsupported type combination.
      error_tok(node->tok, "incompatible types in conditional expression");
    }
    return;
  }
  case ND_COMMA:
    node->lhs = sema_value(node->lhs);
    node->rhs = sema_value(node->rhs);
    node->ty = node->rhs->ty;
    return;
  case ND_MEMBER:
    node->ty = node->member->ty;
    return;
  case ND_ADDR:
    node->ty = pointer_to(node->lhs->ty);
    return;
  case ND_DEREF: {
    node->lhs = sema_value(node->lhs);
    Type *base = type_base(node->lhs->ty);
    if (!base)
      error_tok(node->tok, "invalid pointer dereference");
    if (unwrap_atomic(base)->kind == TY_VOID)
      error_tok(node->tok, "dereferencing a void pointer");

    node->ty = base;
    return;
  }
  case ND_STMT_EXPR:
    if (node->body) {
      Node *stmt = node->body;
      while (stmt->next)
        stmt = stmt->next;
      if (stmt->kind == ND_EXPR_STMT) {
        node->ty = stmt->lhs->ty;
        return;
      }
    }
    node->ty = ty_void;
    return;
  case ND_LABEL_VAL:
    node->ty = pointer_to(ty_void);
    return;
  case ND_CAS:
    node->cas_addr = sema_value(node->cas_addr);
    node->cas_old = sema_value(node->cas_old);
    node->cas_new = sema_value(node->cas_new);
    node->ty = ty_bool;

    if (!is_pointer_type(node->cas_addr->ty))
      error_tok(node->cas_addr->tok, "pointer expected");
    if (!is_pointer_type(node->cas_old->ty))
      error_tok(node->cas_old->tok, "pointer expected");
    return;
  case ND_EXCH:
    node->lhs = sema_value(node->lhs);
    node->rhs = sema_value(node->rhs);
    if (!is_pointer_type(node->lhs->ty))
      error_tok(node->lhs->tok, "pointer expected");
    node->ty = unwrap_atomic(node->lhs->ty)->ptr.base;
    return;
  case ND_ALLOCA:
    node->lhs = sema_value(node->lhs);
    node->ty = pointer_to(ty_void);
    return;
  case ND_VA_START:
  case ND_VA_END:
  case ND_VA_COPY:
    node->ty = ty_void;
    return;
  case ND_POST_INC:
  case ND_POST_DEC:
    node->ty = node->lhs->ty;
    return;
  case ND_EXPR_STMT:
  case ND_RETURN:
  case ND_GOTO_EXPR:
    node->lhs = sema_value(node->lhs);
    return;
  case ND_IF:
  case ND_DO:
    node->cond = sema_value(node->cond);
    return;
  case ND_FOR:
    node->cond = sema_value(node->cond);
    node->inc = sema_value(node->inc);
    return;
  case ND__SEQ: {
    node->ty = ty_void;
    for (size_t idx = 0; idx < node->_seq->len; idx++) {
      Node *n = node->_seq->data[idx];
      if (idx + 1 < node->_seq->len)
        n = sema_value(n);
      else
        add_type(n);
      node->_seq->data[idx] = n;
      node->ty = n->ty;
    }
    return;
  }
  default:
    break;
  }
}

void add_type(Node *node) {
  if (!node)
    return;
  add_type2(node);
  node->category = sema_value_category(node);
}
