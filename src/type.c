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

static Type *enum_integer_type(Type *ty) {
  if (!ty->enumeration || ty->enumeration->state != TAG_COMPLETE)
    return NULL;
  return ty->enumeration->integer_ty;
}

bool is_incomplete_enum_type(Type *ty) {
  ty = unwrap_atomic(ty);
  return ty && ty->kind == TY_ENUM &&
         (!ty->enumeration || ty->enumeration->state != TAG_COMPLETE);
}

bool is_integer(Type *ty) {
  ty = unwrap_atomic(ty);
  if (!ty)
    return false;
  if (ty->kind == TY_ENUM)
    return enum_integer_type(ty) != NULL;
  return basic_types[ty->kind].rank > 0;
}

bool is_unsigned(Type *ty) {
  ty = unwrap_atomic(ty);
  if (ty->kind == TY_ENUM) {
    Type *int_ty = enum_integer_type(ty);
    return int_ty && is_unsigned(int_ty);
  }
  return basic_types[ty->kind].is_unsigned;
}

bool is_flonum(Type *ty) {
  ty = unwrap_atomic(ty);
  return ty->kind == TY_FLOAT || ty->kind == TY_DOUBLE ||
         ty->kind == TY_LDOUBLE;
}

bool is_numeric(Type *ty) { return is_integer(ty) || is_flonum(ty); }

bool is_agg_type(Type *ty) {
  ty = unwrap_atomic(ty);
  return ty && (ty->kind == TY_STRUCT || ty->kind == TY_UNION);
};

bool is_large_agg_type(Type *ty) {
  if (!is_agg_type(ty))
    return false;
  return type_size(ty) > 16;
}

int eightbyte_class(Type *ty, int start_offset) {
  ty = unwrap_atomic(ty);
  bool has_int = false, has_sse = false;
  for (Member *m = ty->record->members; m; m = m->next) {
    int begin = m->offset < start_offset ? start_offset : m->offset;
    int mem_size = type_size(m->ty);
    int end = m->offset + mem_size < start_offset + 8 ? m->offset + mem_size
                                                      : start_offset + 8;
    if (begin >= end)
      continue;
    Type *mt = m->ty;
    while (mt->kind == TY_ARRAY)
      mt = mt->array.elem;
    mt = unwrap_atomic(mt);
    if (is_flonum(mt))
      has_sse = true;
    else if (is_agg_type(mt)) {
      int sub = eightbyte_class(mt, start_offset - m->offset);
      if (sub == CLASS_SSE)
        has_sse = true;
      else
        has_int = true; // CLASS_INT or mixed: INTEGER dominates per ABI
    } else
      has_int = true;
  }
  if (has_int)
    return CLASS_INT; // INTEGER dominates SSE per ABI rule (e)
  if (has_sse)
    return CLASS_SSE;
  return CLASS_INT;
}

// Unaligned fields and x87 arguments require memory on this target.
// Ref: Clang 19.1.7, X86_64ABIInfo::classify (X86.cpp:1925-1950).
static bool requires_arg_memory(Type *ty) {
  ty = unwrap_atomic(ty);
  if (ty->kind == TY_ARRAY)
    return requires_arg_memory(ty->array.elem);
  if (!is_agg_type(ty))
    return ty->kind == TY_LDOUBLE;
  for (Member *m = ty->record->members; m; m = m->next) {
    if (m->offset % type_align(m->ty) || requires_arg_memory(m->ty))
      return true;
  }
  return false;
}

// x86-64 SysV argument register usage. Both zero means MEMORY for a nonempty
// struct.
AbiClass classify_sysv(Type *ty) {
  ty = unwrap_atomic(ty);
  if (!ty)
    return (AbiClass){0, 0};
  if (is_integer(ty) || ty->kind == TY_PTR)
    return (AbiClass){1, 0};
  if (is_flonum(ty))
    return ty->kind == TY_LDOUBLE ? (AbiClass){0, 0} : (AbiClass){0, 1};
  if (ty->kind != TY_STRUCT)
    return (AbiClass){0, 0};
  int size = type_size(ty);
  if (size <= 0 || size > 16 || requires_arg_memory(ty))
    return (AbiClass){0, 0};
  AbiClass cls = {0, 0};
  for (int offset = 0; offset < size; offset += 8) {
    if (eightbyte_class(ty, offset) == CLASS_SSE)
      cls.sse++;
    else
      cls.gp++;
  }
  return cls;
}

int type_size(Type *ty) {
  switch (ty->kind) {
  case TY_ENUM: {
    Type *int_ty = enum_integer_type(ty);
    return int_ty ? type_size(int_ty) : -1;
  }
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
  case TY_ENUM: {
    Type *int_ty = enum_integer_type(ty);
    return int_ty ? type_align(int_ty) : basic_types[TY_ENUM].align;
  }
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

Type *type_integer_promotion(Type *ty) {
  ty = unqualified_type(ty);
  if (ty->kind == TY_ENUM) {
    Type *int_ty = enum_integer_type(ty);
    return int_ty ? int_ty : ty;
  }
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
      if (t1->kind == TY_ENUM) {
        Type *int_ty = enum_integer_type(t1);
        return int_ty && compare_type_impl(int_ty, t2, TYPE_UNQUALIFIED);
      }
      if (t2->kind == TY_ENUM) {
        Type *int_ty = enum_integer_type(t2);
        return int_ty && compare_type_impl(t1, int_ty, TYPE_UNQUALIFIED);
      }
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

Type *vla_of(Type *base, Expr *len) {
  Type *ty = new_type(TY_VLA);
  ty->vla.elem = base;
  ty->vla.len = len;
  return ty;
}

Type *enum_type(void) { return new_type(TY_ENUM); }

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
  ty->record->state = TAG_COMPLETE;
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

// Arithmetic types only. The caller promotes integer operands; floating
// operands are converted directly per C11 6.3.1.8.
Type *type_usual_arithmetic_conversion(Type *t1, Type *t2) {
  t1 = unqualified_type(t1);
  t2 = unqualified_type(t2);

  // If either operand is floating-point
  if (is_flonum(t1) || is_flonum(t2)) {
    if (t1->kind == TY_LDOUBLE || t2->kind == TY_LDOUBLE)
      return ty_ldouble;
    if (t1->kind == TY_DOUBLE || t2->kind == TY_DOUBLE)
      return ty_double;
    return ty_float;
  }

  assert(t1->kind != TY_FUNC && t2->kind != TY_FUNC);

  // Both operands are integers and have already been promoted.
  if (t1 == t2)
    return t1;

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

bool is_pointer_type(Type *ty) {
  ty = unwrap_atomic(ty);
  return ty && ty->kind == TY_PTR;
}
