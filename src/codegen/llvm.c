
#include "dcc.h"
#include <assert.h>
#include <llvm-c/Analysis.h>
#include <llvm-c/Core.h>
#include <llvm-c/Target.h>
#include <llvm-c/TargetMachine.h>
#include <llvm-c/Transforms/PassBuilder.h>
#include <llvm-c/Types.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static LLVMContextRef C;
static LLVMModuleRef M;
static LLVMBuilderRef B;
static LLVMValueRef F;

static HashMap block_labels;
static HashMap func_labels_as_values;
static bool skip_vla_restore;

static LLVMValueRef cmp_nz(LLVMValueRef v);
static LLVMValueRef cmp_ez(LLVMValueRef v);
static LLVMTypeRef type_convert(Type *ty);
static LLVMValueRef load(Type *ty, LLVMValueRef ptr);
static void store(Type *ty, LLVMValueRef ptr, LLVMValueRef v);
static LLVMValueRef llvm_build_alloca_at_entry(LLVMTypeRef ty, char *name);
static void gen_switch_dispatch(SwitchStmt *node, LLVMBasicBlockRef bb_after);

// Explicit object alignment is never weaker than the type's alignment.
static int obj_align(Obj *o) {
  int align = type_align(o->ty);
  return o->align > align ? o->align : align;
}

static void llvm_memset(LLVMValueRef ptr, char byte, size_t n) {
  LLVMValueRef val =
      LLVMConstInt(LLVMInt8TypeInContext(C), (unsigned char)byte, false);
  LLVMValueRef len = LLVMConstInt(LLVMInt64TypeInContext(C), n, false);
  LLVMBuildMemSet(B, ptr, val, len, 1);
}

static void llvm_memcpy(LLVMValueRef dest, LLVMValueRef src, size_t n) {
  LLVMValueRef len = LLVMConstInt(LLVMInt64TypeInContext(C), n, false);
  LLVMBuildMemCpy(B, dest, 1, src, 1, len);
}

// x86-64 SysV _Atomic long double is a 16-byte object, so Clang/LLVM 19
// delegates its load/store to system libatomic's generic entry points.
static LLVMValueRef libatomic_fn(const char *name) {
  LLVMValueRef fn = LLVMGetNamedFunction(M, name);
  if (fn)
    return fn;
  LLVMTypeRef ptr_ty = LLVMPointerTypeInContext(C, 0);
  LLVMTypeRef params[] = {
      LLVMInt64TypeInContext(C),
      ptr_ty,
      ptr_ty,
      LLVMInt32TypeInContext(C),
  };
  LLVMTypeRef fn_ty =
      LLVMFunctionType(LLVMVoidTypeInContext(C), params, 4, false);
  return LLVMAddFunction(M, name, fn_ty);
}

static bool is_atomic_ldouble(Type *ty) {
  return is_atomic_type(ty) && type_kind(ty) == TY_LDOUBLE;
}

static LLVMValueRef atomic_ldouble_tmp(char *name) {
  LLVMTypeRef tmp_ty = LLVMArrayType2(LLVMInt8TypeInContext(C), 16);
  LLVMValueRef tmp = llvm_build_alloca_at_entry(tmp_ty, name);
  LLVMSetAlignment(tmp, 16);
  return tmp;
}

static void call_libatomic(const char *name, LLVMValueRef obj, LLVMValueRef tmp,
                           int order) {
  LLVMValueRef fn = libatomic_fn(name);
  LLVMValueRef args[] = {
      LLVMConstInt(LLVMInt64TypeInContext(C), 16, false),
      obj,
      tmp,
      LLVMConstInt(LLVMInt32TypeInContext(C), order, false),
  };
  LLVMBuildCall2(B, LLVMGlobalGetValueType(fn), fn, args, 4, "");
}

static LLVMValueRef load_atomic_ldouble(Type *ty, LLVMValueRef ptr, int order) {
  LLVMValueRef tmp = atomic_ldouble_tmp("atomic_ld_tmp");
  call_libatomic("__atomic_load", ptr, tmp, order);
  // Ordinary x86_fp80 load from the aligned temp keeps full 80-bit precision.
  LLVMValueRef v = LLVMBuildLoad2(B, type_convert(ty), tmp, "atomic_ld");
  LLVMSetAlignment(v, 16);
  return v;
}

static void store_atomic_ldouble(LLVMValueRef ptr, LLVMValueRef v, int order) {
  LLVMValueRef tmp = atomic_ldouble_tmp("atomic_st_tmp");
  // x86_fp80 stores only its 10 payload bytes; clear the 16-byte slot first
  // so libatomic copies zero padding into the destination object.
  llvm_memset(tmp, 0, 16);
  LLVMValueRef st = LLVMBuildStore(B, v, tmp);
  LLVMSetAlignment(st, 16);
  call_libatomic("__atomic_store", ptr, tmp, order);
}

// Shared intrinsic helper with an explicit overload type.
static LLVMValueRef llvm_intrinsic(const char *name, LLVMTypeRef overload_ty,
                                   LLVMValueRef *args, unsigned arg_count,
                                   const char *call_name) {
  unsigned id = LLVMLookupIntrinsicID(name, strlen(name));
  assert(id);
  LLVMValueRef decl = LLVMGetIntrinsicDeclaration(M, id, &overload_ty, 1);
  return LLVMBuildCall2(B, LLVMGlobalGetValueType(decl), decl, args, arg_count,
                        call_name);
}

static void llvm_va_start(LLVMValueRef ptr) {
  llvm_intrinsic("llvm.va_start", LLVMPointerTypeInContext(C, 0), &ptr, 1, "");
}

static void llvm_va_end(LLVMValueRef ptr) {
  llvm_intrinsic("llvm.va_end", LLVMPointerTypeInContext(C, 0), &ptr, 1, "");
}

static void llvm_va_copy(LLVMValueRef dest, LLVMValueRef src) {
  LLVMValueRef args[] = {dest, src};
  llvm_intrinsic("llvm.va_copy", LLVMPointerTypeInContext(C, 0), args, 2, "");
}

static LLVMValueRef gen_expr(Expr *node);
static LLVMValueRef gen_stmt(Stmt *node);

// AMD64 SysV va_list fields: uint32 gp_offset; uint32 fp_offset;
// void *overflow_arg_area; void *reg_save_area.
static LLVMValueRef va_list_field_ptr(LLVMValueRef ap, unsigned offset) {
  LLVMValueRef idx =
      LLVMConstInt(LLVMInt64TypeInContext(C), (uint64_t)offset, false);
  return LLVMBuildGEP2(B, LLVMInt8TypeInContext(C), ap, &idx, 1, "va_field");
}

static LLVMValueRef va_load_i32(LLVMValueRef ap, unsigned offset, char *name) {
  LLVMValueRef v = LLVMBuildLoad2(B, LLVMInt32TypeInContext(C),
                                  va_list_field_ptr(ap, offset), name);
  LLVMSetAlignment(v, 4);
  return v;
}

static void va_store_i32(LLVMValueRef ap, unsigned offset, LLVMValueRef v) {
  LLVMValueRef st = LLVMBuildStore(B, v, va_list_field_ptr(ap, offset));
  LLVMSetAlignment(st, 4);
}

static LLVMValueRef va_load_ptr(LLVMValueRef ap, unsigned offset, char *name) {
  LLVMValueRef v = LLVMBuildLoad2(B, LLVMPointerTypeInContext(C, 0),
                                  va_list_field_ptr(ap, offset), name);
  LLVMSetAlignment(v, 8);
  return v;
}

static void va_store_ptr(LLVMValueRef ap, unsigned offset, LLVMValueRef v) {
  LLVMValueRef st = LLVMBuildStore(B, v, va_list_field_ptr(ap, offset));
  LLVMSetAlignment(st, 8);
}

static LLVMValueRef va_gep_i8(LLVMValueRef ptr, LLVMValueRef offset,
                              char *name) {
  return LLVMBuildGEP2(B, LLVMInt8TypeInContext(C), ptr, &offset, 1, name);
}

static LLVMValueRef va_align_ptr(LLVMValueRef ptr, int align) {
  LLVMTypeRef i64 = LLVMInt64TypeInContext(C);
  LLVMValueRef p = LLVMBuildPtrToInt(B, ptr, i64, "va_ptr");
  p = LLVMBuildAdd(B, p, LLVMConstInt(i64, (uint64_t)align - 1, false),
                   "va_up");
  p = LLVMBuildUDiv(B, p, LLVMConstInt(i64, (uint64_t)align, false),
                    "va_round");
  p = LLVMBuildMul(B, p, LLVMConstInt(i64, (uint64_t)align, false),
                   "va_aligned");
  return LLVMBuildIntToPtr(B, p, LLVMPointerTypeInContext(C, 0),
                           "va_aligned_ptr");
}

// Ref: Clang 19.1.7,
// EmitX86_64VAArgFromMemory in clang/lib/CodeGen/Targets/X86.cpp.
static LLVMValueRef va_arg_from_memory(LLVMValueRef ap, Type *ty) {
  LLVMValueRef ptr = va_load_ptr(ap, 8, "overflow_arg_area");
  int align = type_align(ty);
  if (align > 8)
    ptr = va_align_ptr(ptr, align);

  int slot_size = align_to(type_size(ty), 8);
  LLVMValueRef next = va_list_field_ptr(ptr, slot_size);
  va_store_ptr(ap, 8, next);

  if (is_large_agg_type(ty))
    return ptr;
  return load(ty, ptr);
}

static LLVMValueRef va_offset_fits(LLVMValueRef offset, int count, int stride,
                                   int limit, char *name) {
  LLVMTypeRef i32 = LLVMInt32TypeInContext(C);
  int max_offset = limit - count * stride;
  return LLVMBuildICmp(B, LLVMIntULE, offset,
                       LLVMConstInt(i32, (uint64_t)max_offset, false), name);
}

static LLVMValueRef va_reg_base(LLVMValueRef ap, LLVMValueRef reg_save,
                                LLVMValueRef offset, unsigned field_offset,
                                int count, int stride, char *name) {
  if (count == 0)
    return NULL;
  LLVMTypeRef i32 = LLVMInt32TypeInContext(C);
  LLVMTypeRef i64 = LLVMInt64TypeInContext(C);
  LLVMValueRef index = LLVMBuildZExt(B, offset, i64, name);
  LLVMValueRef base = va_gep_i8(reg_save, index, name);
  LLVMValueRef next = LLVMBuildAdd(
      B, offset, LLVMConstInt(i32, (uint64_t)(count * stride), false), name);
  va_store_i32(ap, field_offset, next);
  return base;
}

// Ref: Clang 19.1.7,
// X86_64ABIInfo::EmitVAArg in clang/lib/CodeGen/Targets/X86.cpp#L2770-L2825.
// https://github.com/llvm/llvm-project/blob/llvmorg-19.1.7/clang/lib/CodeGen/Targets/X86.cpp#L2770-L2825
// Split-register structures:
// https://github.com/llvm/llvm-project/blob/llvmorg-19.1.7/clang/lib/CodeGen/Targets/X86.cpp#L2830-L2918
// Supports scalar GP/SSE values and aggregates using GP/SSE slots, including
// mixed and split-register structures.
static LLVMValueRef gen_expr_va_arg(VaArgExpr *node) {
  Type *ty = node->base.ty;
  LLVMValueRef ap = gen_expr(node->lhs); // Evaluate ap exactly once.
  ABIClassification cls = classify_sysv(ty);
  ABIRegCounts needed = abi_register_counts(cls);

  if (!needed.gp && !needed.sse)
    return va_arg_from_memory(ap, ty);

  LLVMTypeRef i64 = LLVMInt64TypeInContext(C);
  LLVMValueRef gp_offset = needed.gp ? va_load_i32(ap, 0, "gp_offset") : NULL;
  LLVMValueRef fp_offset = needed.sse ? va_load_i32(ap, 4, "fp_offset") : NULL;
  LLVMValueRef fits = NULL;
  if (needed.gp)
    fits = va_offset_fits(gp_offset, needed.gp, 8, 48, "fits_in_gp");
  if (needed.sse) {
    LLVMValueRef fp_fits =
        va_offset_fits(fp_offset, needed.sse, 16, 176, "fits_in_fp");
    fits = fits ? LLVMBuildAnd(B, fits, fp_fits, "fits_in_regs") : fp_fits;
  }

  LLVMBasicBlockRef in_reg_bb =
      LLVMAppendBasicBlockInContext(C, F, "vaarg.in_reg");
  LLVMBasicBlockRef in_mem_bb =
      LLVMAppendBasicBlockInContext(C, F, "vaarg.in_mem");
  LLVMBasicBlockRef end_bb = LLVMAppendBasicBlockInContext(C, F, "vaarg.end");
  LLVMBuildCondBr(B, fits, in_reg_bb, in_mem_bb);

  LLVMPositionBuilderAtEnd(B, in_reg_bb);
  LLVMValueRef reg_save = va_load_ptr(ap, 16, "reg_save_area");
  LLVMValueRef gp_base =
      va_reg_base(ap, reg_save, gp_offset, 0, needed.gp, 8, "vaarg_gp");
  LLVMValueRef fp_base =
      va_reg_base(ap, reg_save, fp_offset, 4, needed.sse, 16, "vaarg_fp");
  int size = type_size(ty);
  int align = type_align(ty);
  bool direct_gp = needed.sse == 0 && needed.gp > 0 && cls.lo == ABI_INTEGER &&
                   (cls.hi == ABI_NO_CLASS || cls.hi == ABI_INTEGER) &&
                   align <= 8 && size <= needed.gp * 8;
  bool direct_fp = needed.gp == 0 && needed.sse == 1 && cls.lo == ABI_SSE &&
                   align <= 16 && size <= 8;
  LLVMValueRef reg_v;
  if (direct_gp || direct_fp) {
    reg_v = load(ty, direct_gp ? gp_base : fp_base);
  } else {
    // Reassemble each eightbyte from its bank into aligned scratch. Copying
    // only the occupied bytes handles padding without overreading slots.
    LLVMTypeRef scratch_ty = LLVMArrayType2(LLVMInt8TypeInContext(C), 16);
    LLVMValueRef scratch = llvm_build_alloca_at_entry(scratch_ty, "vaarg_tmp");
    LLVMSetAlignment(scratch, align > 16 ? align : 16);
    llvm_memset(scratch, 0, 16);

    ABIClass classes[2] = {cls.lo, cls.hi};
    int gp_slot = 0;
    int fp_slot = 0;
    for (int slot = 0; slot < 2; slot++) {
      ABIClass slot_cls = classes[slot];
      if (slot_cls == ABI_NO_CLASS)
        continue;
      int slot_offset = slot * 8;
      int copy_size = size - slot_offset;
      if (copy_size > 8)
        copy_size = 8;
      if (copy_size <= 0)
        continue;
      LLVMValueRef src;
      if (slot_cls == ABI_INTEGER) {
        src = va_gep_i8(gp_base, LLVMConstInt(i64, gp_slot * 8, false),
                        "vaarg_gp_slot");
        gp_slot++;
      } else {
        src = va_gep_i8(fp_base, LLVMConstInt(i64, fp_slot * 16, false),
                        "vaarg_fp_slot");
        fp_slot++;
      }
      LLVMValueRef dst = va_gep_i8(
          scratch, LLVMConstInt(i64, slot_offset, false), "vaarg_slot");
      llvm_memcpy(dst, src, copy_size);
    }
    reg_v = load(ty, scratch);
  }
  LLVMBuildBr(B, end_bb);

  LLVMPositionBuilderAtEnd(B, in_mem_bb);
  LLVMValueRef mem_v = va_arg_from_memory(ap, ty);
  LLVMBuildBr(B, end_bb);

  LLVMPositionBuilderAtEnd(B, end_bb);
  LLVMValueRef phi = LLVMBuildPhi(B, LLVMTypeOf(reg_v), "vaarg.result");
  LLVMAddIncoming(phi, (LLVMValueRef[]){reg_v, mem_v},
                  (LLVMBasicBlockRef[]){in_reg_bb, in_mem_bb}, 2);
  return phi;
}

// Returns true if the struct type has any bitfield member.
static bool is_struct_bitfield(Type *ty) {
  for (Member *m = ty->record->members; m; m = m->next)
    if (m->is_bitfield)
      return true;
  return false;
}

// Alignment carried by the LLVM storage type itself. Type-level alignment
// overrides on scalars/typedefs are applied to objects, not embedded in the
// scalar LLVM type.
static int llvm_repr_align(Type *ty);

// A record needs raw byte storage when LLVM's natural typed layout differs
// from the C layout: packed records, bitfields, explicit alignment on the
// record or a member, or a member whose LLVM representation has a different
// alignment than the C member layout.
static bool record_uses_custom_storage(Type *ty) {
  if (!ty)
    return false;
  TypeKind kind = type_kind(ty);
  if (kind != TY_STRUCT && kind != TY_UNION)
    return false;
  if (kind == TY_UNION)
    return true;
  Record *record = ty->record;
  if (record->is_packed || is_struct_bitfield(ty))
    return true;
  int natural_align = 1;
  for (Member *m = record->members; m; m = m->next) {
    if (m->align != llvm_repr_align(m->ty))
      return true;
    if (m->align > natural_align)
      natural_align = m->align;
  }
  return record->align != natural_align;
}

static int llvm_repr_align(Type *ty) {
  if (!ty)
    return 1;
  switch (ty->kind) {
  case TY_ATOMIC:
    return llvm_repr_align(ty->atomic.value);
  case TY_ARRAY:
    return llvm_repr_align(ty->array.elem);
  case TY_VLA:
    // VLA objects are represented by a pointer slot.
    return 8;
  case TY_STRUCT:
  case TY_UNION:
    return ty->record->align > 0 ? ty->record->align : 1;
  default: {
    Type natural = *ty;
    natural.align_override = 0;
    return type_align(&natural);
  }
  }
}

static bool contains_custom_storage(Type *ty) {
  if (!ty)
    return false;
  TypeKind kind = type_kind(ty);
  if (kind == TY_ARRAY)
    return contains_custom_storage(ty->array.elem);
  if (kind == TY_STRUCT || kind == TY_UNION) {
    if (record_uses_custom_storage(ty))
      return true;
    for (Member *m = ty->record->members; m; m = m->next) {
      if (contains_custom_storage(m->ty))
        return true;
    }
  }
  return false;
}

static int eightbyte_data_bits(Type *ty, int start_offset) {
  int end_offset = start_offset;
  for (Member *m = ty->record->members; m; m = m->next) {
    int begin = m->offset < start_offset ? start_offset : m->offset;
    int mem_size = type_size(m->ty);
    int end = m->offset + mem_size < start_offset + 8 ? m->offset + mem_size
                                                      : start_offset + 8;
    if (begin < end && end > end_offset)
      end_offset = end;
  }
  int bytes = end_offset - start_offset;
  if (bytes <= 0)
    bytes = 8;
  return bytes * 8;
}

static void sse_eightbyte_scan(Type *ty, int offset, int start_offset,
                               unsigned *float_lane_mask, bool *has_double) {
  if (!ty)
    return;
  TypeKind kind = type_kind(ty);
  if (kind == TY_ARRAY) {
    int elem_size = type_size(ty->array.elem);
    if (elem_size <= 0 || ty->array.len <= 0)
      return;
    for (int i = 0; i < ty->array.len; i++)
      sse_eightbyte_scan(ty->array.elem, offset + i * elem_size, start_offset,
                         float_lane_mask, has_double);
    return;
  }
  if (kind == TY_STRUCT || kind == TY_UNION) {
    if (!ty->record)
      return;
    for (Member *m = ty->record->members; m; m = m->next) {
      if (m->is_bitfield)
        continue;
      sse_eightbyte_scan(m->ty, offset + m->offset, start_offset,
                         float_lane_mask, has_double);
    }
    return;
  }
  int size = type_size(ty);
  if (size <= 0)
    return;
  int begin = offset < start_offset ? start_offset : offset;
  int end = offset + size < start_offset + 8 ? offset + size : start_offset + 8;
  if (begin >= end)
    return;
  if (kind == TY_FLOAT) {
    if (offset == start_offset)
      *float_lane_mask |= 1u;
    if (offset == start_offset + 4)
      *float_lane_mask |= 2u;
  } else if (kind == TY_DOUBLE || kind == TY_LDOUBLE) {
    *has_double = true;
  }
}

static LLVMTypeRef sse_eightbyte_type(Type *ty, int start_offset) {
  unsigned float_lane_mask = 0;
  bool has_double = false;
  sse_eightbyte_scan(ty, 0, start_offset, &float_lane_mask, &has_double);
  if (float_lane_mask == 3)
    return LLVMVectorType(LLVMFloatTypeInContext(C), 2);
  if (float_lane_mask == 1 && !has_double)
    return LLVMFloatTypeInContext(C);
  return LLVMDoubleTypeInContext(C);
}

static LLVMTypeRef abi_coerce_type(Type *ty, ABIClassification cls) {
  if (!is_agg_type(ty) || is_large_agg_type(ty) || type_size(ty) > 16)
    return type_convert(ty);

  LLVMTypeRef slots[2];
  int nslots = 0;
  if (cls.lo != ABI_NO_CLASS) {
    if (cls.lo == ABI_SSE)
      slots[nslots] = sse_eightbyte_type(ty, 0);
    else
      slots[nslots] = LLVMIntTypeInContext(C, eightbyte_data_bits(ty, 0));
    nslots++;
  }
  if (type_size(ty) > 8 && cls.hi != ABI_NO_CLASS) {
    if (cls.hi == ABI_SSE)
      slots[nslots] = sse_eightbyte_type(ty, 8);
    else
      slots[nslots] = LLVMIntTypeInContext(C, eightbyte_data_bits(ty, 8));
    nslots++;
  }
  if (nslots == 0)
    return type_convert(ty);
  if (nslots == 1)
    return slots[0];
  return LLVMStructTypeInContext(C, slots, 2, false);
}

static LLVMValueRef abi_coerce_tmp(Type *ty, char *name) {
  LLVMTypeRef buf = LLVMArrayType2(LLVMInt8TypeInContext(C), 16);
  LLVMValueRef tmp = llvm_build_alloca_at_entry(buf, name);
  int align = type_align(ty);
  LLVMSetAlignment(tmp, align > 16 ? align : 16);
  return tmp;
}

static LLVMValueRef coerce_value(LLVMValueRef v, Type *ty,
                                 LLVMTypeRef to_type) {
  LLVMValueRef tmp = abi_coerce_tmp(ty, "coerce_tmp");
  store(ty, tmp, v);
  LLVMValueRef r = LLVMBuildLoad2(B, to_type, tmp, "");
  LLVMSetAlignment(r, 1);
  return r;
}

static LLVMValueRef uncoerce_value(LLVMValueRef v, Type *ty) {
  LLVMValueRef tmp = abi_coerce_tmp(ty, "uncoerce_tmp");
  LLVMValueRef st = LLVMBuildStore(B, v, tmp);
  LLVMSetAlignment(st, 1);
  LLVMValueRef r = LLVMBuildLoad2(B, type_convert(ty), tmp, "");
  LLVMSetAlignment(r, 1);
  return r;
}

typedef enum {
  ABI_RET_DIRECT,
  ABI_RET_COERCED,
  ABI_RET_SRET,
} ABIReturnKind;

typedef struct {
  ABIReturnKind kind;
  LLVMTypeRef llvm_ty;
  int align;
} ABIReturnDecision;

// Common return ABI decision for function types, declarations, calls,
// return statements, default returns and hidden-parameter indexing.
// Ref: Clang 19.1.7, X86_64ABIInfo::classifyReturnType in
// clang/lib/CodeGen/Targets/X86.cpp.
static ABIReturnDecision decide_abi_return(Type *ty) {
  ABIReturnDecision d = {0};
  if (!is_agg_type(ty)) {
    d.kind = ABI_RET_DIRECT;
    d.llvm_ty = type_convert(ty);
    return d;
  }

  ABIClassification cls = classify_sysv(ty);
  if (cls.lo == ABI_MEMORY || cls.hi == ABI_MEMORY) {
    // MEMORY includes small aggregates with unaligned/packed members, not
    // only aggregates larger than two eightbytes. Both caller and callee use
    // a hidden first sret pointer, which also consumes one GP argument slot.
    d.kind = ABI_RET_SRET;
    d.llvm_ty = LLVMVoidTypeInContext(C);
    d.align = type_align(ty);
    return d;
  }

  d.kind = ABI_RET_COERCED;
  if (cls.lo == ABI_X87 && (cls.hi == ABI_X87UP || cls.hi == ABI_NO_CLASS)) {
    // A struct/union containing long double is returned in st0 as x86_fp80,
    // not as a pair of SSE/INTEGER eightbytes.
    d.llvm_ty = LLVMX86FP80TypeInContext(C);
  } else {
    d.llvm_ty = abi_coerce_type(ty, cls);
  }
  return d;
}

// Reserve all slots or none, so later arguments can still use the registers.
// Ref: AMD64 psABI 3.2.3 and Clang's X86_64ABIInfo::computeInfo.
// https://github.com/llvm/llvm-project/blob/llvmorg-19.1.7/clang/lib/CodeGen/Targets/X86.cpp#L2721-L2734
static bool reserve_arg_regs(ABIRegCounts *available, ABIRegCounts needed) {
  if ((!needed.gp && !needed.sse) || needed.gp > available->gp ||
      needed.sse > available->sse)
    return false;
  available->gp -= needed.gp;
  available->sse -= needed.sse;
  return true;
}

static LLVMTypeRef byte_array_type(Type *ty) {
  return LLVMArrayType2(LLVMInt8TypeInContext(C), type_size(ty));
}

// Exact-size record storage with a zero-length vector alignment anchor.
// Union values use integer chunks so copies preserve padding and alignment
// without splitting x86_fp80 into bytes; nonstandard struct layouts reuse
// the same storage and alignment anchor.
// Ref: AMD64 psABI 3.2.3 (classification follows C object layout).
static LLVMTypeRef exact_record_type(int size, int align) {
  if (size <= 0)
    return LLVMInt8TypeInContext(C);
  if (align < 1)
    align = 1;
  int chunk = align < 8 ? align : 8;
  LLVMTypeRef chunks =
      LLVMArrayType2(LLVMIntTypeInContext(C, chunk * 8), size / chunk);
  if (align <= 8)
    return chunks;
  LLVMTypeRef anchor =
      LLVMArrayType2(LLVMVectorType(LLVMInt8TypeInContext(C), align), 0);
  LLVMTypeRef fields[] = {chunks, anchor};
  return LLVMStructTypeInContext(C, fields, 2, false);
}

typedef enum {
  ABI_ARG_SCALAR,
  ABI_ARG_COERCED,
  ABI_ARG_BYVAL_SMALL,
  ABI_ARG_BYVAL_LARGE,
} ABIArgKind;

typedef struct {
  ABIArgKind kind;
  LLVMTypeRef llvm_ty;
  LLVMTypeRef byval_ty;
  int align;
} ABIArgDecision;

// Common argument ABI decision for function types, declaration attrs, calls,
// and parameter reception.
// Ref: Clang 19.1.7, X86_64ABIInfo::computeInfo in
// clang/lib/CodeGen/Targets/X86.cpp.
static ABIArgDecision decide_abi_arg(ABIRegCounts *available, Type *ty) {
  ABIArgDecision d = {0};
  ABIClassification cls = classify_sysv(ty);
  ABIRegCounts needed = abi_register_counts(cls);
  if (!is_agg_type(ty)) {
    reserve_arg_regs(available, needed);
    d.kind = ABI_ARG_SCALAR;
    d.llvm_ty = type_convert(ty);
    return d;
  }
  if (is_large_agg_type(ty)) {
    d.kind = ABI_ARG_BYVAL_LARGE;
    d.llvm_ty = LLVMPointerTypeInContext(C, 0);
    d.byval_ty = type_convert(ty);
    d.align = MAX(8, type_align(ty));
    return d;
  }

  if ((cls.lo == ABI_NO_CLASS && cls.hi == ABI_NO_CLASS) ||
      reserve_arg_regs(available, needed)) {
    d.kind = ABI_ARG_COERCED;
    d.llvm_ty = abi_coerce_type(ty, cls);
    return d;
  }

  d.kind = ABI_ARG_BYVAL_SMALL;
  d.llvm_ty = LLVMPointerTypeInContext(C, 0);
  d.byval_ty = byte_array_type(ty);
  d.align = MAX(8, type_align(ty));
  return d;
}

static void add_attr_at(LLVMValueRef fn_or_call, unsigned idx,
                        LLVMAttributeRef attr, bool callsite) {
  if (callsite)
    LLVMAddCallSiteAttribute(fn_or_call, idx, attr);
  else
    LLVMAddAttributeAtIndex(fn_or_call, idx, attr);
}

static void add_sret_attr(LLVMValueRef fn_or_call, unsigned idx, Type *ret_ty,
                          int align, bool callsite) {
  unsigned sret_kind = LLVMGetEnumAttributeKindForName("sret", strlen("sret"));
  LLVMAttributeRef sret =
      LLVMCreateTypeAttribute(C, sret_kind, type_convert(ret_ty));
  add_attr_at(fn_or_call, idx, sret, callsite);
  unsigned align_kind =
      LLVMGetEnumAttributeKindForName("align", strlen("align"));
  LLVMAttributeRef align_attr =
      LLVMCreateEnumAttribute(C, align_kind, (uint64_t)align);
  add_attr_at(fn_or_call, idx, align_attr, callsite);
}

static void add_byval_attrs(LLVMValueRef fn_or_call, unsigned idx,
                            ABIArgDecision d, bool callsite) {
  if (d.kind != ABI_ARG_BYVAL_SMALL && d.kind != ABI_ARG_BYVAL_LARGE)
    return;
  unsigned byval_kind =
      LLVMGetEnumAttributeKindForName("byval", strlen("byval"));
  LLVMAttributeRef byval = LLVMCreateTypeAttribute(C, byval_kind, d.byval_ty);
  add_attr_at(fn_or_call, idx, byval, callsite);
  unsigned align_kind =
      LLVMGetEnumAttributeKindForName("align", strlen("align"));
  LLVMAttributeRef align =
      LLVMCreateEnumAttribute(C, align_kind, (uint64_t)d.align);
  add_attr_at(fn_or_call, idx, align, callsite);
}

static char *get_var_real_name(Obj *var) { return var->asm_label ?: var->name; }

static LLVMTypeRef type_convert(Type *ty) {
  if (ty->kind == TY_ATOMIC)
    return type_convert(ty->atomic.value);
  switch (ty->kind) {
  case TY_VOID:
    return LLVMVoidTypeInContext(C);
  case TY_BOOL:
  case TY_CHAR:
  case TY_SCHAR:
  case TY_UCHAR:
    return LLVMInt8TypeInContext(C);
  case TY_SHORT:
  case TY_USHORT:
    return LLVMInt16TypeInContext(C);
  case TY_INT:
  case TY_UINT:
  case TY_ENUM:
    return LLVMInt32TypeInContext(C);
  case TY_LONG:
  case TY_ULONG:
  case TY_LLONG:
  case TY_ULLONG:
    return LLVMInt64TypeInContext(C);
  case TY_FLOAT:
    return LLVMFloatTypeInContext(C);
  case TY_DOUBLE:
    return LLVMDoubleTypeInContext(C);
  case TY_LDOUBLE:
    return LLVMX86FP80TypeInContext(C);
  case TY_PTR:
    return LLVMPointerTypeInContext(C, 0);
  case TY_ARRAY: {
    int repr_array_len = MAX(0, ty->array.len);
    return LLVMArrayType2(type_convert(ty->array.elem), repr_array_len);
  }
  case TY_STRUCT: {
    if (record_uses_custom_storage(ty))
      return exact_record_type(type_size(ty), ty->record->align);
    Member *members = ty->record->members;
    size_t member_count = next_iter_count(members);
    LLVMTypeRef *members_type = calloc(member_count, sizeof(LLVMTypeRef));
    size_t members_type_idx = 0;
    for (Member *m = members; m; m = m->next)
      members_type[members_type_idx++] = type_convert(m->ty);
    assert(member_count == members_type_idx);
    LLVMTypeRef r =
        LLVMStructTypeInContext(C, members_type, member_count, false);
    free(members_type);
    return r;
  }
  case TY_FUNC: {
    ABIReturnDecision ret = decide_abi_return(ty->func.ret);
    bool has_sret = ret.kind == ABI_RET_SRET;
    size_t llvm_param_count = ty->func.count + (has_sret ? 1 : 0);
    LLVMTypeRef *params = calloc(llvm_param_count, sizeof(LLVMTypeRef));
    {
      size_t params_idx = 0;
      if (has_sret)
        params[params_idx++] = type_convert(pointer_to(ty->func.ret));
      ABIRegCounts available = {has_sret ? 5 : 6, 8};
      for (int i = 0; i < ty->func.count; i++) {
        ABIArgDecision d = decide_abi_arg(&available, ty->func.params[i]);
        params[params_idx++] = d.llvm_ty;
      }
      assert(params_idx == llvm_param_count);
    }

    LLVMTypeRef ret_ty = ret.llvm_ty;
    // Old-style f() has no prototype; keep the existing vararg ABI.
    bool is_variadic =
        ty->func.kind == FUNC_VARIADIC || ty->func.kind == FUNC_NO_PROTO;
    LLVMTypeRef r =
        LLVMFunctionType(ret_ty, params, llvm_param_count, is_variadic);
    free(params);
    return r;
  }
  case TY_UNION:
    return exact_record_type(type_size(ty), ty->record->align);
  case TY_VLA:
    return type_convert(pointer_to(ty->vla.elem));
  default:
    break;
  }
  unreachable();
}

// x86-64 SysV little-endian long double is a 10-byte payload in a 16-byte slot.
static void write_x86_fp80(void *dst, long double val) {
  memset(dst, 0, 16);
  memcpy(dst, &val, 10);
}

// Build floating constants without rounding x86_fp80 through double.
static LLVMValueRef llvm_const_float(long double val, Type *ty) {
  if (type_kind(ty) == TY_LDOUBLE) {
    uint64_t words[2];
    write_x86_fp80(words, val);
    LLVMValueRef bits =
        LLVMConstIntOfArbitraryPrecision(LLVMIntTypeInContext(C, 80), 2, words);
    return LLVMConstBitCast(bits, LLVMX86FP80TypeInContext(C));
  }
  return LLVMConstReal(type_convert(ty), (double)val);
}

// x86-64 little-endian buffer helpers.
static void write_buf(char *buf, uint64_t val, int sz) {
  assert(sz == 1 || sz == 2 || sz == 4 || sz == 8);
  memcpy(buf, &val, sz);
}

static uint64_t bitfield_mask(int width) {
  if (width <= 0)
    return 0;
  if (width >= 64)
    return ~0ULL;
  return (1ULL << width) - 1;
}

static void write_float_buf(char *buf, long double val, Type *ty) {
  TypeKind kind = type_kind(ty);
  if (kind == TY_FLOAT) {
    float v = (float)val;
    memcpy(buf, &v, sizeof(v));
  } else if (kind == TY_DOUBLE) {
    double v = (double)val;
    memcpy(buf, &v, sizeof(v));
  } else if (kind == TY_LDOUBLE) {
    write_x86_fp80(buf, val);
  } else {
    unreachable();
  }
}

// Access only the bytes spanned by a bitfield so packed structs near the end
// of an object cannot read or write past their storage.
static int bitfield_unit_bytes(Member *mem) {
  int bytes = (mem->bit_offset + mem->bit_width + 7) / 8;
  int max = type_size(mem->ty);
  if (bytes < 1)
    bytes = 1;
  return bytes > max ? max : bytes;
}

static void fill_bitfield_member(Member *m, Initializer *child, uint8_t *buf) {
  if (!child->value)
    return;
  ConstValue *v = child->value;
  uint64_t raw = v->kind == CONST_INT ? v->integer : (uint64_t)v->floating;
  int bytes = bitfield_unit_bytes(m);
  uint64_t prev = 0;
  for (int i = 0; i < bytes; i++)
    prev |= (uint64_t)buf[m->offset + i] << (i * 8);
  uint64_t mask = bitfield_mask(m->bit_width);
  uint64_t merged = prev | ((raw & mask) << m->bit_offset);
  for (int i = 0; i < bytes; i++)
    buf[m->offset + i] = merged >> (i * 8);
}

// Fill a byte buffer with the initial values for a bitfield-containing
// aggregate. DCC's flat-bit-counter layout may produce overlapping storage
// units, so we build a raw byte-level representation instead of typed LLVM
// struct members. Relocation values are skipped; collect_relocs_rec handles
// them separately as native LLVM constants.
static void fill_init_buf(Type *ty, Initializer *init, uint8_t *buf) {
  if (!init)
    return;
  TypeKind kind = type_kind(ty);
  if (kind == TY_ARRAY) {
    if (!init->children)
      return;
    int elem_size = type_size(ty->array.elem);
    for (int i = 0; i < ty->array.len; i++)
      fill_init_buf(ty->array.elem, init->children[i], buf + i * elem_size);
    return;
  }
  if (kind == TY_STRUCT) {
    if (!init->children)
      return;
    for (Member *m = ty->record->members; m; m = m->next) {
      Initializer *child = init->children[m->idx];
      if (!child)
        continue;
      if (m->is_bitfield)
        fill_bitfield_member(m, child, buf);
      else
        fill_init_buf(m->ty, child, buf + m->offset);
    }
    return;
  }
  if (kind == TY_UNION) {
    if (!init->mem || !init->children)
      return;
    Member *m = init->mem;
    Initializer *child = init->children[m->idx];
    if (!child)
      return;
    if (m->is_bitfield)
      fill_bitfield_member(m, child, buf);
    else
      fill_init_buf(m->ty, child, buf + m->offset);
    return;
  }

  if (!init->value)
    return;
  ConstValue *v = init->value;
  if (v->kind == CONST_ADDR) {
    if (v->addr.base)
      return; // Relocation handled by collect_relocs_rec.
    write_buf((char *)buf, (uint64_t)v->addr.offset, type_size(ty));
    return;
  }
  if (is_flonum(ty))
    write_float_buf((char *)buf, v->floating, ty);
  else
    write_buf((char *)buf, v->integer, type_size(ty));
}

// Generate a relocation initializer for a scalar (non-bitfield) member.
// Returns NULL if the member does not require a relocation.
static LLVMValueRef gen_scalar_reloc_init(Type *ty, Initializer *init) {
  if (!init || !init->value || init->value->kind != CONST_ADDR)
    return NULL;
  ConstValue *cv = init->value;
  Expr *base = cv->addr.base;
  if (!base)
    return NULL;

  if (is_flonum(ty))
    return NULL;
  LLVMTypeRef llvm_ty = type_convert(ty);

  if (base->kind == ND_LABEL_VAL) {
    LabelValExpr *label = as_label_val_expr(base);
    LLVMValueRef target_fn = (LLVMValueRef)label->parent_fn->codegen_data;
    assert(target_fn);
    LLVMBasicBlockRef bb = hashmap_get(&block_labels, label->unique_label);
    if (!bb) {
      bb = LLVMAppendBasicBlockInContext(C, target_fn, label->unique_label);
      hashmap_put(&block_labels, label->unique_label, bb);
    }
    LLVMValueRef block = LLVMBlockAddress(target_fn, bb);
    return is_pointer_type(ty) ? block : LLVMConstPtrToInt(block, llvm_ty);
  }

  assert(base->kind == ND_VAR);
  VarExpr *var = as_var_expr(base);
  LLVMValueRef target_val = (LLVMValueRef)var->var->codegen_data;
  assert(target_val);
  LLVMValueRef i8_ptr = target_val;
  if (is_pointer_type(ty) || cv->addr.offset != 0) {
    LLVMValueRef byte_offset = LLVMConstInt(LLVMInt64TypeInContext(C),
                                            (uint64_t)cv->addr.offset, true);
    i8_ptr =
        LLVMConstGEP2(LLVMInt8TypeInContext(C), target_val, &byte_offset, 1);
  }
  if (is_pointer_type(ty))
    return LLVMConstBitCast(i8_ptr, llvm_ty);
  return LLVMConstPtrToInt(i8_ptr, llvm_ty);
}

typedef struct {
  int offset;
  int size;
  LLVMValueRef val;
} RelocEntry;

// Growable array of relocation entries in emission order.
ARRAY_DEFINE(RelocArray, RelocEntry, reloc_array_push, 8)

// Recursively collect relocation entries from a type tree, including nested
// arrays and aggregate members within the outer bitfield struct.
static void collect_relocs_rec(Type *ty, Initializer *init, int base_offset,
                               RelocArray *relocs) {
  if (!init)
    return;
  TypeKind kind = type_kind(ty);
  if (kind == TY_ARRAY) {
    if (!init->children)
      return;
    int elem_size = type_size(ty->array.elem);
    for (int i = 0; i < ty->array.len; i++)
      collect_relocs_rec(ty->array.elem, init->children[i],
                         base_offset + i * elem_size, relocs);
    return;
  }
  if (kind == TY_STRUCT) {
    if (!init->children)
      return;
    for (Member *m = ty->record->members; m; m = m->next) {
      Initializer *child = init->children[m->idx];
      if (!child || m->is_bitfield)
        continue;
      collect_relocs_rec(m->ty, child, base_offset + m->offset, relocs);
    }
    return;
  }
  if (kind == TY_UNION) {
    if (!init->mem || !init->children)
      return;
    Member *m = init->mem;
    Initializer *child = init->children[m->idx];
    if (!child || m->is_bitfield)
      return;
    collect_relocs_rec(m->ty, child, base_offset + m->offset, relocs);
    return;
  }
  LLVMValueRef val = gen_scalar_reloc_init(ty, init);
  if (val)
    reloc_array_push(relocs, (RelocEntry){base_offset, type_size(ty), val});
}

static LLVMValueRef init_storage_global(Type *ty, Initializer *init) {
  int sz = type_size(ty);
  uint8_t *buf = calloc(sz, 1);
  fill_init_buf(ty, init, buf);

  RelocArray reloc_list = {};
  collect_relocs_rec(ty, init, 0, &reloc_list);
  int n_reloc = reloc_list.len;

  // Build LLVM struct elements: [k x i8] gaps + relocation values
  int max_elems = n_reloc * 2 + 1;
  LLVMValueRef *elems = calloc(max_elems, sizeof(LLVMValueRef));
  int n_elems = 0;
  int pos = 0;

  for (int i = 0; i < n_reloc; i++) {
    RelocEntry *re = &reloc_list.data[i];
    if (re->offset > pos) {
      int gap = re->offset - pos;
      LLVMValueRef *gap_bytes = calloc(gap, sizeof(LLVMValueRef));
      for (int j = 0; j < gap; j++) {
        gap_bytes[j] =
            LLVMConstInt(LLVMInt8TypeInContext(C), buf[pos + j], false);
      }
      elems[n_elems++] =
          LLVMConstArray(LLVMInt8TypeInContext(C), gap_bytes, gap);
      free(gap_bytes);
    }
    elems[n_elems++] = re->val;
    pos = re->offset + re->size;
  }

  if (pos < sz) {
    int gap = sz - pos;
    LLVMValueRef *gap_bytes = calloc(gap, sizeof(LLVMValueRef));
    for (int j = 0; j < gap; j++) {
      gap_bytes[j] =
          LLVMConstInt(LLVMInt8TypeInContext(C), buf[pos + j], false);
    }
    elems[n_elems++] = LLVMConstArray(LLVMInt8TypeInContext(C), gap_bytes, gap);
    free(gap_bytes);
  }

  bool packed = ((ty->kind == TY_STRUCT || ty->kind == TY_UNION) &&
                 ty->record->is_packed) ||
                n_reloc > 0;
  LLVMValueRef r = LLVMConstStructInContext(C, elems, n_elems, packed);
  free(elems);
  free(reloc_list.data);
  free(buf);
  return r;
}

static LLVMValueRef init_global_data(Type *ty, Initializer *init) {
  LLVMTypeRef llvm_ty = type_convert(ty);
  LLVMValueRef init_val;
  TypeKind kind = type_kind(ty);
  if (kind == TY_ARRAY) {
    LLVMValueRef *cv_array = calloc(ty->array.len, sizeof(LLVMValueRef));
    for (int i = 0; i < ty->array.len; i++) {
      cv_array[i] = init_global_data(ty->array.elem, init->children[i]);
    }
    init_val =
        LLVMConstArray2(type_convert(ty->array.elem), cv_array, ty->array.len);
    free(cv_array);
  } else if (kind == TY_STRUCT) {
    if (record_uses_custom_storage(ty)) {
      init_val = init_storage_global(ty, init);
    } else {
      Member *members = ty->record->members;
      size_t member_count = next_iter_count(members);
      LLVMValueRef *cv_array = calloc(member_count, sizeof(LLVMValueRef));
      size_t cv_array_idx = 0;
      for (Member *m = members; m; m = m->next)
        cv_array[cv_array_idx++] =
            init_global_data(m->ty, init->children[m->idx]);
      assert(cv_array_idx == member_count);
      init_val = LLVMConstNamedStruct(type_convert(ty), cv_array, member_count);
      free(cv_array);
    }
  } else if (kind == TY_UNION) {
    init_val = init_storage_global(ty, init);
  } else if (!init->value) {
    init_val = LLVMConstNull(llvm_ty);
  } else {
    ConstValue *v = init->value;
    if (is_flonum(ty)) {
      init_val = llvm_const_float(v->floating, ty);
    } else if (v->kind == CONST_ADDR) {
      Expr *base = v->addr.base;
      int64_t offset = v->addr.offset;
      if (!base) {
        if (kind == TY_PTR) {
          if (offset == 0) {
            init_val = LLVMConstNull(llvm_ty);
          } else {
            LLVMValueRef bits = LLVMConstInt(LLVMInt64TypeInContext(C),
                                             (uint64_t)offset, false);
            init_val = LLVMConstIntToPtr(bits, llvm_ty);
          }
        } else {
          init_val = LLVMConstInt(llvm_ty, (uint64_t)offset, !is_unsigned(ty));
        }
      } else {
        init_val = gen_scalar_reloc_init(ty, init);
      }
    } else if (v->kind == CONST_INT) {
      if (kind == TY_PTR) {
        if (v->integer == 0) {
          init_val = LLVMConstNull(llvm_ty);
        } else {
          LLVMValueRef bits =
              LLVMConstInt(LLVMInt64TypeInContext(C), v->integer, false);
          init_val = LLVMConstIntToPtr(bits, llvm_ty);
        }
      } else {
        init_val = LLVMConstInt(llvm_ty, v->integer, !is_unsigned(ty));
      }
    } else {
      init_val = llvm_const_float(v->floating, ty);
    }
  }
  return init_val;
}

static void llvm_add_enum_attr(LLVMValueRef v, const char *name) {
  unsigned kind = LLVMGetEnumAttributeKindForName(name, strlen(name));
  LLVMAttributeRef attr = LLVMCreateEnumAttribute(C, kind, 0);
  LLVMAddAttributeAtIndex(v, LLVMAttributeFunctionIndex, attr);
}

static void llvm_set_value_attr(Obj *o, LLVMValueRef v) {
  if (o->kind == OBJ_FUNCTION) {
    // GNU policy overrides the C11 inline hint.
    if (o->inline_policy == INLINE_ALWAYS)
      llvm_add_enum_attr(v, "alwaysinline");
    else if (o->inline_policy == INLINE_NEVER)
      llvm_add_enum_attr(v, "noinline");
    else if (o->is_inline)
      llvm_add_enum_attr(v, "inlinehint");
    if (o->is_noreturn)
      llvm_add_enum_attr(v, "noreturn");
  } else {
    LLVMSetAlignment(v, obj_align(o));
    if (opt_fcommon && o->is_tentative) {
      LLVMSetLinkage(v, LLVMCommonLinkage);
    }
    if (o->is_tls) {
      LLVMSetThreadLocal(v, true);
    }
  }

  if (o->linkage == LINK_INTERNAL ||
      (o->kind == OBJ_GLOBAL && o->linkage == LINK_NONE)) {
    LLVMSetLinkage(v, LLVMInternalLinkage);
  }
  if (!o->is_definition) {
    LLVMSetLinkage(v, LLVMExternalLinkage);
  }
  // A pure inline always_inline body is only for inlining, not an external
  // definition.
  if (is_inline_definition(o) && !should_skip_inline_definition(o))
    LLVMSetLinkage(v, LLVMAvailableExternallyLinkage);
  if (o->linkage == LINK_EXTERNAL && o->visibility != VISIBILITY_UNSPECIFIED) {
    LLVMSetVisibility(v, o->visibility == VISIBILITY_HIDDEN
                             ? LLVMHiddenVisibility
                             : LLVMDefaultVisibility);
  }
}

// create br instruction if current block is not terminataed. It seems that if
// there are more than one br in same block, it will be an ub situation
static void llvm_build_terminator_br(LLVMBasicBlockRef dest) {
  if (!LLVMGetBasicBlockTerminator(LLVMGetInsertBlock(B))) {
    LLVMBuildBr(B, dest);
  }
}

static void new_block(char *name) {
  LLVMBasicBlockRef blk_name = LLVMAppendBasicBlockInContext(C, F, name);
  llvm_build_terminator_br(blk_name);
  LLVMPositionBuilderAtEnd(B, blk_name);
}

static LLVMValueRef llvm_stack_save(void) {
  return llvm_intrinsic("llvm.stacksave", LLVMPointerTypeInContext(C, 0), NULL,
                        0, "vla_save");
}

static void llvm_stack_restore(LLVMValueRef save) {
  llvm_intrinsic("llvm.stackrestore", LLVMPointerTypeInContext(C, 0), &save, 1,
                 "");
}

static void llvm_vla_restore(VlaScope *vla) {
  if (!vla || !vla->save || skip_vla_restore)
    return;
  if (LLVMGetBasicBlockTerminator(LLVMGetInsertBlock(B)))
    return;
  llvm_stack_restore((LLVMValueRef)vla->save);
}

enum { I8, I16, I32, I64, U8, U16, U32, U64, F32, F64, F80, PTR };

static int get_type_id(Type *ty) {
  switch (type_kind(ty)) {
  case TY_BOOL:
    return I8;
  case TY_CHAR:
  case TY_SCHAR:
  case TY_UCHAR:
    return is_unsigned(ty) ? U8 : I8;
  case TY_SHORT:
  case TY_USHORT:
    return is_unsigned(ty) ? U16 : I16;
  case TY_INT:
  case TY_UINT:
  case TY_ENUM:
    return is_unsigned(ty) ? U32 : I32;
  case TY_LONG:
  case TY_ULONG:
  case TY_LLONG:
  case TY_ULLONG:
    return is_unsigned(ty) ? U64 : I64;
  case TY_FLOAT:
    return F32;
  case TY_DOUBLE:
    return F64;
  case TY_LDOUBLE:
    return F80;
  case TY_FUNC:
  case TY_ARRAY:
  case TY_PTR:
  case TY_VLA:
    return PTR;
  case TY_STRUCT:
  case TY_UNION:
    break;
  }
  unreachable();
}
enum { CAST_NOP = -1, CAST_INVALID = -2 };

static int cast_table[12][12] = {
    [I8] =
        {
            [I8] = CAST_NOP,
            [I16] = LLVMSExt,
            [I32] = LLVMSExt,
            [I64] = LLVMSExt,
            [U8] = CAST_NOP,
            [U16] = LLVMSExt,
            [U32] = LLVMSExt,
            [U64] = LLVMSExt,
            [F32] = LLVMSIToFP,
            [F64] = LLVMSIToFP,
            [F80] = LLVMSIToFP,
            [PTR] = LLVMIntToPtr,
        },
    [I16] =
        {
            [I8] = LLVMTrunc,
            [I16] = CAST_NOP,
            [I32] = LLVMSExt,
            [I64] = LLVMSExt,
            [PTR] = LLVMIntToPtr,
            [U8] = LLVMTrunc,
            [U16] = CAST_NOP,
            [U32] = LLVMSExt,
            [U64] = LLVMSExt,
            [F32] = LLVMSIToFP,
            [F64] = LLVMSIToFP,
            [F80] = LLVMSIToFP,
        },
    [I32] =
        {
            [I8] = LLVMTrunc,
            [I16] = LLVMTrunc,
            [I32] = CAST_NOP,
            [I64] = LLVMSExt,
            [PTR] = LLVMIntToPtr,
            [U8] = LLVMTrunc,
            [U16] = LLVMTrunc,
            [U32] = CAST_NOP,
            [U64] = LLVMSExt,
            [F32] = LLVMSIToFP,
            [F64] = LLVMSIToFP,
            [F80] = LLVMSIToFP,
        },
    [I64] =
        {
            [I8] = LLVMTrunc,
            [I16] = LLVMTrunc,
            [I32] = LLVMTrunc,
            [I64] = CAST_NOP,
            [PTR] = LLVMIntToPtr,
            [U8] = LLVMTrunc,
            [U16] = LLVMTrunc,
            [U32] = LLVMTrunc,
            [U64] = CAST_NOP,
            [F32] = LLVMSIToFP,
            [F64] = LLVMSIToFP,
            [F80] = LLVMSIToFP,
        },
    [U8] =
        {
            [I8] = CAST_NOP,
            [I16] = LLVMZExt,
            [I32] = LLVMZExt,
            [I64] = LLVMZExt,
            [PTR] = LLVMIntToPtr,
            [U8] = CAST_NOP,
            [U16] = LLVMZExt,
            [U32] = LLVMZExt,
            [U64] = LLVMZExt,
            [F32] = LLVMUIToFP,
            [F64] = LLVMUIToFP,
            [F80] = LLVMUIToFP,
        },
    [U16] =
        {
            [I8] = LLVMTrunc,
            [I16] = CAST_NOP,
            [I32] = LLVMZExt,
            [I64] = LLVMZExt,
            [PTR] = LLVMIntToPtr,
            [U8] = LLVMTrunc,
            [U16] = CAST_NOP,
            [U32] = LLVMZExt,
            [U64] = LLVMZExt,
            [F32] = LLVMUIToFP,
            [F64] = LLVMUIToFP,
            [F80] = LLVMUIToFP,
        },
    [U32] =
        {
            [I8] = LLVMTrunc,
            [I16] = LLVMTrunc,
            [I32] = CAST_NOP,
            [I64] = LLVMZExt,
            [PTR] = LLVMIntToPtr,
            [U8] = LLVMTrunc,
            [U16] = LLVMTrunc,
            [U32] = CAST_NOP,
            [U64] = LLVMZExt,
            [F32] = LLVMUIToFP,
            [F64] = LLVMUIToFP,
            [F80] = LLVMUIToFP,
        },
    [U64] =
        {
            [I8] = LLVMTrunc,
            [I16] = LLVMTrunc,
            [I32] = LLVMTrunc,
            [I64] = CAST_NOP,
            [PTR] = LLVMIntToPtr,
            [U8] = LLVMTrunc,
            [U16] = LLVMTrunc,
            [U32] = LLVMTrunc,
            [U64] = CAST_NOP,
            [F32] = LLVMUIToFP,
            [F64] = LLVMUIToFP,
            [F80] = LLVMUIToFP,
        },
    [F32] =
        {
            [I8] = LLVMFPToSI,
            [I16] = LLVMFPToSI,
            [I32] = LLVMFPToSI,
            [I64] = LLVMFPToSI,
            [U8] = LLVMFPToUI,
            [U16] = LLVMFPToUI,
            [U32] = LLVMFPToUI,
            [U64] = LLVMFPToUI,
            [F32] = CAST_NOP,
            [F64] = LLVMFPExt,
            [F80] = LLVMFPExt,
            [PTR] = CAST_INVALID,
        },
    [F64] =
        {
            [I8] = LLVMFPToSI,
            [I16] = LLVMFPToSI,
            [I32] = LLVMFPToSI,
            [I64] = LLVMFPToSI,
            [U8] = LLVMFPToUI,
            [U16] = LLVMFPToUI,
            [U32] = LLVMFPToUI,
            [U64] = LLVMFPToUI,
            [F32] = LLVMFPTrunc,
            [F64] = CAST_NOP,
            [F80] = LLVMFPExt,
            [PTR] = CAST_INVALID,
        },
    [F80] =
        {
            [I8] = LLVMFPToSI,
            [I16] = LLVMFPToSI,
            [I32] = LLVMFPToSI,
            [I64] = LLVMFPToSI,
            [U8] = LLVMFPToUI,
            [U16] = LLVMFPToUI,
            [U32] = LLVMFPToUI,
            [U64] = LLVMFPToUI,
            [F32] = LLVMFPTrunc,
            [F64] = LLVMFPTrunc,
            [F80] = CAST_NOP,
            [PTR] = CAST_INVALID,
        },
    [PTR] =
        {
            [I8] = LLVMPtrToInt,
            [I16] = LLVMPtrToInt,
            [I32] = LLVMPtrToInt,
            [I64] = LLVMPtrToInt,
            [U8] = LLVMPtrToInt,
            [U16] = LLVMPtrToInt,
            [U32] = LLVMPtrToInt,
            [U64] = LLVMPtrToInt,
            [PTR] = CAST_NOP,
            [F32] = CAST_INVALID,
            [F64] = CAST_INVALID,
            [F80] = CAST_INVALID,
        },
};

static LLVMValueRef cast(LLVMValueRef v, Type *from, Type *to, Token *tok) {
  TypeKind to_kind = type_kind(to);
  if (to_kind == TY_VOID || is_agg_type(to)) {
    return v;
  }
  if (to_kind == TY_BOOL) {
    // special case: (bool)x -> (char)!!x
    v = cmp_nz(v);
    return LLVMBuildCast(B, LLVMZExt, v, type_convert(to), "cast_bool");
  }
  int from_id = get_type_id(from);
  int to_id = get_type_id(to);
  int op = cast_table[from_id][to_id];
  if (op == CAST_NOP) {
    return v;
  } else if (op == CAST_INVALID) {
    error_tok(tok, "Invalid type cast");
  }
  return LLVMBuildCast(B, (LLVMOpcode)op, v, type_convert(to), "cast");
}

// Generate a pointer-arithmetic index value extended to a 64-bit integer.
//
// LLVM's getelementptr sign-extends a narrow index operand to the pointer
// width.  For C this is wrong when the index type is an unsigned type
// narrower than the pointer (e.g. `unsigned char`): such a value must be
// zero-extended.  We therefore widen the index here according to its own
// signedness so the subsequent GEP sees a full-width value.
static LLVMValueRef gen_ptr_index(Expr *idx) {
  LLVMValueRef v = gen_expr(idx);
  return LLVMBuildIntCast2(B, v, LLVMInt64TypeInContext(C),
                           !is_unsigned(idx->ty), "ptr_idx");
}

// Return a pointer's element stride in bytes. VLA sizes are read from the
// runtime size slot created by the parser.
static LLVMValueRef gen_ptr_elem_size(Type *base) {
  if (type_kind(base) == TY_VLA)
    return load(base->vla.size->ty, (LLVMValueRef)base->vla.size->codegen_data);
  return LLVMConstInt(LLVMInt64TypeInContext(C), type_size(base), false);
}

// GNU void* and function pointer arithmetic steps by bytes via i8 GEPs.
static LLVMTypeRef ptr_gep_elem_type(Type *base) {
  TypeKind kind = type_kind(base);
  if (kind == TY_VOID || kind == TY_FUNC)
    return LLVMInt8TypeInContext(C);
  return type_convert(base);
}

static LLVMValueRef bf_load_unit(Member *mem, LLVMValueRef ptr,
                                 bool is_volatile, int align) {
  int sz = type_size(mem->ty);
  int bytes = bitfield_unit_bytes(mem);
  LLVMTypeRef ity = LLVMIntTypeInContext(C, sz * 8);
  LLVMValueRef unit =
      LLVMBuildLoad2(B, LLVMIntTypeInContext(C, bytes * 8), ptr, "bf_unit");
  LLVMSetAlignment(unit, align < 1 ? 1 : align);
  if (is_volatile)
    LLVMSetVolatile(unit, true);
  if (bytes < sz)
    unit = LLVMBuildZExt(B, unit, ity, "bf_unit_ext");
  return unit;
}

static LLVMValueRef bf_extract(Member *mem, LLVMValueRef unit) {
  int sz = type_size(mem->ty);
  LLVMTypeRef ity = LLVMIntTypeInContext(C, sz * 8);
  uint64_t bf_mask = bitfield_mask(mem->bit_width);

  // (unit >> bit_offset) & mask
  LLVMValueRef v = LLVMBuildLShr(
      B, unit, LLVMConstInt(ity, mem->bit_offset, false), "bf_shr");
  v = LLVMBuildAnd(B, v, LLVMConstInt(ity, bf_mask, false), "bf_mask");

  // Sign-extend if the declared type is signed
  if (!is_unsigned(mem->ty) && mem->bit_width > 0) {
    int shift_amt = sz * 8 - mem->bit_width;
    v = LLVMBuildShl(B, v, LLVMConstInt(ity, shift_amt, false), "bf_sext_shl");
    v = LLVMBuildAShr(B, v, LLVMConstInt(ity, shift_amt, false),
                      "bf_sext_ashr");
  }
  return v;
}

// Read a bitfield value from its storage unit. `ptr` points to the
// start of the storage unit byte (from GEP into the [N x i8] array).
static LLVMValueRef bf_load(Member *mem, LLVMValueRef ptr, int align) {
  return bf_extract(mem, bf_load_unit(mem, ptr, false, align));
}

// Merge a value into a bitfield unit and store; return the merged unit.
static LLVMValueRef bf_store_unit(Member *mem, LLVMValueRef ptr,
                                  LLVMValueRef unit, LLVMValueRef val,
                                  bool is_volatile, int align) {
  int sz = type_size(mem->ty);
  int bytes = bitfield_unit_bytes(mem);
  LLVMTypeRef ity = LLVMIntTypeInContext(C, sz * 8);
  uint64_t bf_mask = bitfield_mask(mem->bit_width);

  // Clear old bits: unit & ~(mask << bit_offset)
  LLVMValueRef cleared = LLVMBuildAnd(
      B, unit, LLVMConstInt(ity, ~(bf_mask << mem->bit_offset), false),
      "bf_clear");

  // Mask new value and shift into position
  LLVMValueRef masked =
      LLVMBuildAnd(B, val, LLVMConstInt(ity, bf_mask, false), "bf_val_mask");
  LLVMValueRef shifted = LLVMBuildShl(
      B, masked, LLVMConstInt(ity, mem->bit_offset, false), "bf_shl");

  LLVMValueRef merged = LLVMBuildOr(B, cleared, shifted, "bf_merge");
  LLVMValueRef store_val = merged;
  if (bytes < sz)
    store_val = LLVMBuildTrunc(B, merged, LLVMIntTypeInContext(C, bytes * 8),
                               "bf_trunc");
  LLVMValueRef store_v = LLVMBuildStore(B, store_val, ptr);
  LLVMSetAlignment(store_v, align < 1 ? 1 : align);
  if (is_volatile)
    LLVMSetVolatile(store_v, true);
  return merged;
}

// Store a value into a bitfield. `ptr` points to the start of the
// storage unit byte. Performs read-modify-write.
static void bf_store(Member *mem, LLVMValueRef ptr, LLVMValueRef val,
                     int align) {
  LLVMValueRef unit = bf_load_unit(mem, ptr, false, align);
  bf_store_unit(mem, ptr, unit, val, false, align);
}

static LLVMValueRef gen_addr(Expr *node) {
  switch (node->kind) {
  case ND_VAR: {
    VarExpr *var = as_var_expr(node);
    // the variable ptr has been stored in codegen_data
    Type *ty = node->ty;
    if (type_kind(ty) == TY_VLA)
      // VLA objects store their actual base address in a pointer slot.
      return load(pointer_to(ty->vla.elem),
                  (LLVMValueRef)var->var->codegen_data);
    return (LLVMValueRef)var->var->codegen_data;
  }
  case ND_UNARY: {
    UnaryExpr *unary = as_unary_expr(node);
    if (unary->base.unary_op == UO_DEREF)
      return gen_expr(unary->lhs);
    break;
  }
  case ND_MEMBER: {
    MemberExpr *member = as_member_expr(node);
    LLVMValueRef ptr = gen_addr(member->lhs);
    Type *lhs_ty = member->lhs->ty;
    if (type_kind(lhs_ty) == TY_UNION) {
      // union type doesn't need gep
      return ptr;
    }
    if (record_uses_custom_storage(lhs_ty)) {
      // Custom storage uses explicit C byte offsets (including bitfields).
      LLVMValueRef idx = LLVMConstInt(LLVMInt32TypeInContext(C),
                                      member->member->offset, false);
      return LLVMBuildGEP2(B, LLVMInt8TypeInContext(C), ptr, &idx, 1, "");
    }
    return LLVMBuildStructGEP2(B, type_convert(lhs_ty), ptr,
                               member->member->idx, "mem_GEP");
  }
  case ND_FUNCALL:
  case ND_VA_ARG:
    if (is_agg_type(node->ty)) {
      LLVMValueRef v = gen_expr(node);
      if (is_large_agg_type(node->ty)) {
        return v;
      }

      LLVMValueRef sagg_addr = llvm_build_alloca_at_entry(
          type_convert(node->ty), "small_agg_funcall_addr");
      LLVMSetAlignment(sagg_addr, type_align(node->ty));
      store(node->ty, sagg_addr, v);
      return sagg_addr;
    }
    break;
  case ND_CAST: {
    CastExpr *cast = as_cast_expr(node);
    if (cast->base.cast_kind == CAST_LVALUE_TO_RVALUE && is_agg_type(node->ty))
      return gen_addr(cast->lhs);
    break;
  }
  case ND_BINARY: {
    BinaryExpr *binary = as_binary_expr(node);
    switch (binary->base.binary_op) {
    case BO_COMMA:
      gen_expr(binary->lhs);
      // Only internal compound literals remain lvalue comma expressions.
      return gen_addr(binary->rhs);
    case BO_ASSIGN:
      if (is_agg_type(node->ty)) {
        gen_expr(node);
        return gen_addr(binary->lhs);
      }
      break;
    default:
      break;
    }
    break;
  }
  case ND_STMT_EXPR:
  case ND_COND:
    if (is_agg_type(node->ty)) {
      if (!is_large_agg_type(node->ty)) {
        LLVMValueRef val = gen_expr(node);
        LLVMValueRef tmp =
            llvm_build_alloca_at_entry(type_convert(node->ty), "tmp");
        LLVMSetAlignment(tmp, type_align(node->ty));
        store(node->ty, tmp, val);
        return tmp;
      }
      // if it's large_agg_type, gen_expr will return ptr directly
      return gen_expr(node);
    }
    break;
  case ND_VLA_PTR: {
    VlaPtrExpr *var = as_vla_ptr_expr(node);
    return (LLVMValueRef)var->var->codegen_data;
  }
  }

  error_tok(node->tok, "not an lvalue");
}

static int align_gcd(int a, int b) {
  if (a < 1)
    a = 1;
  if (b < 0)
    b = -b;
  while (b) {
    int t = a % b;
    a = b;
    b = t;
  }
  return a;
}

static int lvalue_align(Expr *node);

// Alignment guaranteed for a pointer expression, traced through arithmetic,
// array decay and address-of to the originating lvalue. Unknown provenance
// keeps the dereferenced type's natural alignment.
static int pointer_align(Expr *node, int natural) {
  if (!node)
    return natural;
  switch (node->kind) {
  case ND_UNARY: {
    UnaryExpr *unary = as_unary_expr(node);
    if (unary->base.unary_op == UO_ADDR)
      return MIN(lvalue_align(unary->lhs), natural);
    break;
  }
  case ND_CAST: {
    CastExpr *cast = as_cast_expr(node);
    if (cast->base.cast_kind == CAST_ARRAY_TO_POINTER)
      return MIN(lvalue_align(cast->lhs), natural);
    if (cast->base.cast_kind == CAST_LVALUE_TO_RVALUE)
      return pointer_align(cast->lhs, natural);
    break;
  }
  case ND_BINARY: {
    BinaryExpr *binary = as_binary_expr(node);
    if ((binary->base.binary_op == BO_ADD ||
         binary->base.binary_op == BO_SUB) &&
        is_pointer_type(binary->base.ty)) {
      int base = pointer_align(binary->lhs, natural);
      int elem_size = type_size(type_base(binary->base.ty));
      if (elem_size > 0)
        base = align_gcd(base, elem_size);
      return base;
    }
    break;
  }
  default:
    break;
  }
  return natural;
}

// Guaranteed address alignment of an lvalue. Offset arithmetic through packed
// or custom records can lower it even when the member type is naturally
// aligned.
static int lvalue_align(Expr *node) {
  if (!node)
    return 1;
  switch (node->kind) {
  case ND_VAR:
    return obj_align(as_var_expr(node)->var);
  case ND_MEMBER: {
    MemberExpr *member = as_member_expr(node);
    Type *lhs_ty = member->lhs->ty;
    int offset = type_kind(lhs_ty) == TY_UNION ? 0 : member->member->offset;
    int align = align_gcd(lvalue_align(member->lhs), offset);
    int type_al = type_align(member->member->ty);
    return type_al > 0 ? MIN(align, type_al) : align;
  }
  case ND_UNARY: {
    UnaryExpr *unary = as_unary_expr(node);
    if (unary->base.unary_op == UO_DEREF)
      return pointer_align(unary->lhs, llvm_repr_align(node->ty));
    break;
  }
  case ND_CAST: {
    CastExpr *cast = as_cast_expr(node);
    if (cast->base.cast_kind == CAST_LVALUE_TO_RVALUE)
      return lvalue_align(cast->lhs);
    break;
  }
  case ND_BINARY: {
    BinaryExpr *binary = as_binary_expr(node);
    if (binary->base.binary_op == BO_COMMA)
      return lvalue_align(binary->rhs);
    if (binary->base.binary_op == BO_ASSIGN && is_agg_type(node->ty))
      return lvalue_align(binary->lhs);
    break;
  }
  default:
    break;
  }
  int align = type_align(node->ty);
  return align > 0 ? align : 1;
}

// Return the ptr if pointee_ty is large agg or vla.
// Or load basic type/small agg type value from ptr
static LLVMValueRef load_aligned(Type *pointee_ty, LLVMValueRef ptr,
                                 int align) {
  if (is_atomic_ldouble(pointee_ty))
    return load_atomic_ldouble(pointee_ty, ptr, 5);
  switch (pointee_ty->kind) {
  case TY_ARRAY:
  case TY_FUNC:
    unreachable();
  case TY_STRUCT:
  case TY_UNION:
  case TY_VLA:
    if (is_agg_type(pointee_ty) && !is_large_agg_type(pointee_ty)) {
      // load small agg type directly
      break;
    }
    // we can't load them so we just return the ptr
    return ptr;
  }

  int natural = llvm_repr_align(pointee_ty);
  if (align > natural)
    align = natural;
  if (align < 1)
    align = 1;
  LLVMValueRef load_v =
      LLVMBuildLoad2(B, type_convert(pointee_ty), ptr, "load");
  // LLVM atomic memory operation needs restrict alignment
  LLVMSetAlignment(load_v, align);
  if (is_atomic_type(pointee_ty))
    LLVMSetOrdering(load_v, LLVMAtomicOrderingSequentiallyConsistent);
  if (type_quals(pointee_ty) & QUAL_VOLATILE)
    LLVMSetVolatile(load_v, true);
  return load_v;
}

static LLVMValueRef load(Type *ty, LLVMValueRef ptr) {
  return load_aligned(ty, ptr, type_align(ty));
}

static void store_aligned(Type *ty, LLVMValueRef ptr, LLVMValueRef v,
                          int align) {
  if (is_atomic_ldouble(ty)) {
    store_atomic_ldouble(ptr, v, 5);
    return;
  }
  switch (ty->kind) {
  case TY_STRUCT:
  case TY_UNION: {
    if (is_large_agg_type(ty)) {
      // v is the agg ptr if it is large agg
      llvm_memcpy(ptr, v, type_size(ty));
      return;
    }
    // small agg type is already loaded in v by gen_expr
  }
  default:
    break;
  }
  int natural = llvm_repr_align(ty);
  if (align > natural)
    align = natural;
  if (align < 1)
    align = 1;
  LLVMValueRef store_v = LLVMBuildStore(B, v, ptr);
  // LLVM atomic memory operation needs restrict alignment
  LLVMSetAlignment(store_v, align);
  if (is_atomic_type(ty))
    LLVMSetOrdering(store_v, LLVMAtomicOrderingSequentiallyConsistent);
  if (type_quals(ty) & QUAL_VOLATILE)
    LLVMSetVolatile(store_v, true);
}

static void store(Type *ty, LLVMValueRef ptr, LLVMValueRef v) {
  store_aligned(ty, ptr, v, type_align(ty));
}

// Return i1, so do not use it as _Bool(i8) type directly
static LLVMValueRef cmp_nz(LLVMValueRef v) {
  LLVMTypeRef vty = LLVMTypeOf(v);
  LLVMTypeKind vk = LLVMGetTypeKind(vty);
  LLVMValueRef zero = LLVMConstNull(vty);
  if (vk == LLVMIntegerTypeKind || vk == LLVMPointerTypeKind) {
    return LLVMBuildICmp(B, LLVMIntNE, v, zero, "cmp_nz_i");
  }
  // Unordered not-equal makes NaN truthy, as required for C _Bool conversion.
  return LLVMBuildFCmp(B, LLVMRealUNE, v, zero, "cmp_nz_f");
}

// Return i1, so do not use it as _Bool(i8) type directly
static LLVMValueRef cmp_ez(LLVMValueRef v) {
  LLVMTypeRef vty = LLVMTypeOf(v);
  LLVMTypeKind vk = LLVMGetTypeKind(vty);
  LLVMValueRef zero = LLVMConstNull(vty);
  if (vk == LLVMIntegerTypeKind || vk == LLVMPointerTypeKind) {
    return LLVMBuildICmp(B, LLVMIntEQ, v, zero, "cmp_ez_i");
  }
  return LLVMBuildFCmp(B, LLVMRealOEQ, v, zero, "cmp_ez_f");
}

static LLVMValueRef logic_short_circuit(BinaryExpr *node, bool is_and) {
  new_block("logic_short_circuit");
  LLVMValueRef lhs = gen_expr(node->lhs);
  LLVMValueRef lhs_check = cmp_nz(lhs);
  LLVMBasicBlockRef start_block = LLVMGetInsertBlock(B);
  LLVMBasicBlockRef next_block =
      LLVMAppendBasicBlockInContext(C, F, is_and ? "and_next" : "or_next");
  LLVMBasicBlockRef merge_block =
      LLVMAppendBasicBlockInContext(C, F, is_and ? "and_merge" : "or_merge");

  if (is_and) {
    LLVMBuildCondBr(B, lhs_check, next_block, merge_block);
  } else {
    LLVMBuildCondBr(B, lhs_check, merge_block, next_block);
  }

  LLVMPositionBuilderAtEnd(B, next_block);
  LLVMValueRef rhs = gen_expr(node->rhs);
  LLVMValueRef rhs_check = cmp_nz(rhs);
  // update then block which maybe updated by sub-expression
  next_block = LLVMGetInsertBlock(B);
  llvm_build_terminator_br(merge_block);

  LLVMPositionBuilderAtEnd(B, merge_block);
  LLVMValueRef phi =
      LLVMBuildPhi(B, LLVMInt1TypeInContext(C), is_and ? "and_phi" : "or_phi");
  LLVMAddIncoming(phi, (LLVMValueRef[]){lhs_check, rhs_check},
                  (LLVMBasicBlockRef[]){start_block, next_block}, 2);
  LLVMValueRef ext = LLVMBuildZExt(B, phi, LLVMInt32TypeInContext(C),
                                   is_and ? "zext_and" : "zext_or");
  return ext;
}

static LLVMValueRef build_bitcast_to_integer_type(Type *ty, LLVMValueRef v) {
  TypeKind kind = type_kind(ty);
  if (kind == TY_FLOAT) {
    return LLVMBuildBitCast(B, v, type_convert(ty_int), "bitcast_float_int");
  }
  if (kind == TY_DOUBLE) {
    return LLVMBuildBitCast(B, v, type_convert(ty_long), "bitcast_double_long");
  }
  return v;
}

static LLVMValueRef build_bitcast_from_integer_type(Type *ty, LLVMValueRef v) {
  if (is_flonum(ty))
    return LLVMBuildBitCast(B, v, type_convert(ty), "bitcast_int_float");
  return v;
}

static LLVMOpcode sa_op_code(CompoundAssignExpr *node) {
  Type *ty = node->compute_ty;
  bool fp = is_flonum(ty);
  bool uns = is_unsigned(ty);
  switch (node->base.base.binary_op) {
  case BO_ADD_ASSIGN:
    return fp ? LLVMFAdd : LLVMAdd;
  case BO_SUB_ASSIGN:
    return fp ? LLVMFSub : LLVMSub;
  case BO_MUL_ASSIGN:
    return fp ? LLVMFMul : LLVMMul;
  case BO_DIV_ASSIGN:
    return fp ? LLVMFDiv : uns ? LLVMUDiv : LLVMSDiv;
  case BO_MOD_ASSIGN:
    return uns ? LLVMURem : LLVMSRem;
  case BO_BITAND_ASSIGN:
    return LLVMAnd;
  case BO_BITOR_ASSIGN:
    return LLVMOr;
  case BO_BITXOR_ASSIGN:
    return LLVMXor;
  case BO_SHL_ASSIGN:
    return LLVMShl;
  case BO_SHR_ASSIGN:
    return uns ? LLVMLShr : LLVMAShr;
  default:
    unreachable();
  }
}

// Direct atomicrmw needs matching storage/compute LLVM types and only works
// for the ops LLVM provides atomically.
static bool can_use_atomic_rmw(CompoundAssignExpr *node) {
  if (type_convert(node->base.base.ty) != type_convert(node->compute_ty))
    return false;
  bool fp = is_flonum(node->compute_ty);
  switch (node->base.base.binary_op) {
  case BO_ADD_ASSIGN:
  case BO_SUB_ASSIGN:
    return true;
  case BO_BITAND_ASSIGN:
  case BO_BITOR_ASSIGN:
  case BO_BITXOR_ASSIGN:
    return !fp;
  default:
    return false;
  }
}

// Evaluate the address and rhs once. Each retry recomputes the stored
// value from the latest atomic load.
static LLVMValueRef build_sa_atomic_rmw(CompoundAssignExpr *node,
                                        LLVMValueRef ptr, LLVMValueRef rhs) {
  BinaryExpr *bin = &node->base;
  Type *store_ty = bin->base.ty;
  Type *compute_ty = node->compute_ty;
  LLVMOpcode op = sa_op_code(node);

  new_block("atomic_rmw");
  LLVMBasicBlockRef bb_body = LLVMAppendBasicBlockInContext(C, F, "armw_body");
  LLVMBasicBlockRef bb_cond = LLVMAppendBasicBlockInContext(C, F, "armw_cond");
  LLVMBasicBlockRef bb_merge =
      LLVMAppendBasicBlockInContext(C, F, "armw_merge");
  llvm_build_terminator_br(bb_body);
  LLVMPositionBuilderAtEnd(B, bb_body);
  LLVMValueRef old_storage = load(bin->lhs->ty, ptr);
  LLVMValueRef old_v = cast(old_storage, store_ty, compute_ty, bin->base.tok);
  LLVMValueRef new_v = LLVMBuildBinOp(B, op, old_v, rhs, "armw_op");
  LLVMValueRef new_storage = cast(new_v, compute_ty, store_ty, bin->base.tok);
  llvm_build_terminator_br(bb_cond);
  LLVMPositionBuilderAtEnd(B, bb_cond);
  // bitcast to integer if it is non integer family
  // because LLVM doesn't support fp type rmw operation
  LLVMValueRef old_bits = build_bitcast_to_integer_type(store_ty, old_storage);
  LLVMValueRef new_bits = build_bitcast_to_integer_type(store_ty, new_storage);
  LLVMValueRef cas_result = LLVMBuildAtomicCmpXchg(
      B, ptr, old_bits, new_bits, LLVMAtomicOrderingSequentiallyConsistent,
      LLVMAtomicOrderingSequentiallyConsistent, false);
  if (type_quals(bin->lhs->ty) & QUAL_VOLATILE)
    LLVMSetVolatile(cas_result, true);
  LLVMValueRef cond =
      LLVMBuildExtractValue(B, cas_result, 1, "armw_cas_result");
  LLVMBuildCondBr(B, cond, bb_merge, bb_body);
  LLVMPositionBuilderAtEnd(B, bb_merge);
  return new_storage;
}

static LLVMValueRef llvm_const_one(Type *ty) {
  if (is_flonum(ty)) {
    return LLVMConstReal(type_convert(ty), 1);
  }
  return LLVMConstInt(type_convert(ty), 1, false);
}

static LLVMValueRef llvm_build_alloca_at_entry(LLVMTypeRef ty, char *name) {
  LLVMBasicBlockRef bb_prev = LLVMGetInsertBlock(B);
  LLVMBasicBlockRef bb_entry = LLVMGetFirstBasicBlock(F);
  assert(bb_entry);
  LLVMValueRef inst_terminator = LLVMGetBasicBlockTerminator(bb_entry);
  if (inst_terminator) {
    LLVMPositionBuilderBefore(B, inst_terminator);
  } else {
    LLVMPositionBuilderAtEnd(B, bb_entry);
  }

  LLVMValueRef v = LLVMBuildAlloca(B, ty, name);

  LLVMPositionBuilderAtEnd(B, bb_prev);

  return v;
}

static LLVMValueRef gen_expr_post_inc_dec(UnaryExpr *node, bool is_inc) {
  if (is_atomic_ldouble(node->lhs->ty))
    error_tok(node->base.tok,
              "unsupported atomic long double increment/decrement");
  LLVMValueRef ptr = gen_addr(node->lhs);
  int align = lvalue_align(node->lhs);
  Type *lhs_ty = node->lhs->ty;

  if (is_pointer_type(lhs_ty)) {
    Type *pointee = type_base(lhs_ty);
    if (is_atomic_type(lhs_ty)) {
      int64_t step = is_inc ? type_size(pointee) : -type_size(pointee);
      LLVMValueRef delta =
          LLVMConstInt(LLVMInt64TypeInContext(C), (uint64_t)step, true);
      LLVMValueRef old_int =
          LLVMBuildAtomicRMW(B, LLVMAtomicRMWBinOpAdd, ptr, delta,
                             LLVMAtomicOrderingSequentiallyConsistent, false);
      return LLVMBuildIntToPtr(B, old_int, LLVMPointerTypeInContext(C, 0),
                               "postinc_ptr");
    }
    LLVMValueRef result = NULL;
    LLVMValueRef ptr2 = load_aligned(lhs_ty, ptr, align);
    LLVMTypeRef gep_elem_ty = ptr_gep_elem_type(pointee);
    if (is_inc) {
      LLVMValueRef one = LLVMConstInt(LLVMInt64TypeInContext(C), 1, false);
      result = LLVMBuildGEP2(B, gep_elem_ty, ptr2, &one, 1, "");
    } else {
      LLVMValueRef neg_one = LLVMConstInt(LLVMInt64TypeInContext(C), -1, true);
      result = LLVMBuildGEP2(B, gep_elem_ty, ptr2, &neg_one, 1, "");
    }
    store_aligned(lhs_ty, ptr, result, align);
    return ptr2;
  }

  LLVMValueRef one = llvm_const_one(lhs_ty);
  Member *bitfield = NULL;
  if (node->lhs->kind == ND_MEMBER) {
    MemberExpr *member = as_member_expr(node->lhs);
    if (member->member->is_bitfield)
      bitfield = member->member;
  }
  if (bitfield) {
    LLVMValueRef old = bf_load(bitfield, ptr, align);

    LLVMValueRef result = NULL;

    if (is_flonum(lhs_ty) && is_inc) {
      result = LLVMBuildFAdd(B, old, one, "");
    } else if (is_flonum(lhs_ty) && !is_inc) {
      result = LLVMBuildFSub(B, old, one, "");
    } else if (is_inc) {
      result = LLVMBuildAdd(B, old, one, "");
    } else {
      result = LLVMBuildSub(B, old, one, "");
    }

    bf_store(bitfield, ptr, result, align);
    return old;
  }

  if (is_atomic_type(lhs_ty)) {
    LLVMValueRef old = NULL;
    if (is_flonum(lhs_ty)) {
      old = LLVMBuildAtomicRMW(
          B, is_inc ? LLVMAtomicRMWBinOpFAdd : LLVMAtomicRMWBinOpFSub, ptr, one,
          LLVMAtomicOrderingSequentiallyConsistent, false);
    } else {
      old = LLVMBuildAtomicRMW(
          B, is_inc ? LLVMAtomicRMWBinOpAdd : LLVMAtomicRMWBinOpSub, ptr, one,
          LLVMAtomicOrderingSequentiallyConsistent, false);
    }
    return old;
  }

  LLVMValueRef result = NULL;
  LLVMValueRef old = load_aligned(lhs_ty, ptr, align);
  if (is_flonum(lhs_ty) && is_inc) {
    result = LLVMBuildFAdd(B, old, one, "");
  } else if (is_flonum(lhs_ty) && !is_inc) {
    result = LLVMBuildFSub(B, old, one, "");
  } else if (is_inc) {
    result = LLVMBuildAdd(B, old, one, "");
  } else {
    result = LLVMBuildSub(B, old, one, "");
  }
  store_aligned(lhs_ty, ptr, result, align);
  return old;
}

static LLVMValueRef gen_expr_cond(CondExpr *node) {
  LLVMValueRef cond_value = gen_expr(node->cond);
  LLVMValueRef cond = cmp_nz(cond_value);
  LLVMBasicBlockRef bb_then = LLVMAppendBasicBlockInContext(C, F, "cond_then");
  LLVMBasicBlockRef bb_else = LLVMAppendBasicBlockInContext(C, F, "cond_else");
  LLVMBasicBlockRef bb_merge =
      LLVMAppendBasicBlockInContext(C, F, "cond_merge");
  LLVMBuildCondBr(B, cond, bb_then, bb_else);
  LLVMPositionBuilderAtEnd(B, bb_then);
  LLVMValueRef then_v;
  if (node->then) {
    then_v = gen_expr(node->then);
  } else {
    // GNU a ?: b reuses the original condition value for the true branch.
    then_v = cast(cond_value, node->cond->ty, node->base.ty, node->base.tok);
  }

  // update then block which maybe updated by sub-expression
  bb_then = LLVMGetInsertBlock(B);
  llvm_build_terminator_br(bb_merge);
  LLVMPositionBuilderAtEnd(B, bb_else);
  LLVMValueRef else_v = gen_expr(node->_else);

  // update else block which maybe updated by sub-expression
  bb_else = LLVMGetInsertBlock(B);
  llvm_build_terminator_br(bb_merge);
  LLVMPositionBuilderAtEnd(B, bb_merge);
  // ternary operator returns void, e.g.
  // 1 ? -2 : (void)-1;
  if (node->base.ty->kind == TY_VOID) {
    return NULL;
  }
  LLVMTypeRef phi_ty = NULL;
  if (is_agg_type(node->base.ty)) {
    if (is_large_agg_type(node->base.ty)) {
      // the large agg value in ternary expression should be treated as ptr.
      // because it's store as ptr type in LLVM
      phi_ty = type_convert(pointer_to(node->base.ty));
    } else {
      // small agg type, return value directly
      phi_ty = type_convert(node->base.ty);
    }
  } else {
    phi_ty = type_convert(node->base.ty);
  }
  if (node->base.ty->kind != TY_VOID) {
    LLVMValueRef phi = LLVMBuildPhi(B, phi_ty, "cond_merge_phi");
    LLVMAddIncoming(phi, (LLVMValueRef[]){then_v, else_v},
                    (LLVMBasicBlockRef[]){bb_then, bb_else}, 2);
    return phi;
  }
  return NULL;
}

static LLVMValueRef gen_expr_funcall(FuncallExpr *node) {
  LLVMValueRef F = gen_expr(node->lhs);
  LLVMValueRef sret_ptr = NULL;
  // extract the function type from ponter because LLVM only can recognise
  // this format
  Type *F_ty = node->func_ty;
  ABIReturnDecision ret = decide_abi_return(F_ty->func.ret);
  bool has_sret = ret.kind == ABI_RET_SRET;
  size_t arg_count = node->args.len + (has_sret ? 1 : 0);
  LLVMValueRef *args = calloc(arg_count, sizeof(LLVMValueRef));
  ABIArgDecision *arg_decisions =
      calloc(node->args.len ? node->args.len : 1, sizeof(ABIArgDecision));
  size_t arg_idx = 0;
  if (has_sret) {
    sret_ptr = llvm_build_alloca_at_entry(type_convert(F_ty->func.ret),
                                          "funcall_sret_ptr");
    LLVMSetAlignment(sret_ptr, ret.align);
    // passed as first argument
    args[arg_idx++] = sret_ptr;
  }

  ABIRegCounts available = {has_sret ? 5 : 6, 8};
  array_for_index(&node->args, i) {
    Expr *arg = node->args.data[i];
    LLVMValueRef v = gen_expr(arg);
    ABIArgDecision d = decide_abi_arg(&available, arg->ty);
    arg_decisions[i] = d;
    if (d.kind == ABI_ARG_COERCED) {
      v = coerce_value(v, arg->ty, d.llvm_ty);
    } else if (d.kind == ABI_ARG_BYVAL_SMALL ||
               (d.kind == ABI_ARG_BYVAL_LARGE && lvalue_align(arg) < d.align)) {
      // C object size includes tail padding; byval requires ABI alignment.
      // Copy into an aligned tmp to preserve padding and ensure alignment.
      LLVMValueRef tmp = llvm_build_alloca_at_entry(d.byval_ty, "byval_tmp");
      LLVMSetAlignment(tmp, d.align);
      store(arg->ty, tmp, v);
      v = tmp;
    }
    args[arg_idx++] = v;
  }

  bool ret_void = F_ty->func.ret->kind == TY_VOID || has_sret;

  LLVMValueRef r = LLVMBuildCall2(B, type_convert(F_ty), F, args, arg_count,
                                  ret_void ? "" : "funcall");
  array_for_index(&node->args, i) {
    size_t idx = i + (has_sret ? 1 : 0);
    add_byval_attrs(r, idx + 1, arg_decisions[i], true);
  }
  if (has_sret)
    add_sret_attr(r, 1, F_ty->func.ret, ret.align, true);
  free(arg_decisions);
  free(args);

  if (ret.kind == ABI_RET_SRET)
    return load(node->base.ty, sret_ptr);
  if (ret.kind == ABI_RET_COERCED)
    return uncoerce_value(r, node->base.ty);
  return r;
}

static LLVMValueRef gen_expr_ptr_add(BinaryExpr *node) {
  Type *lbase = type_base(node->lhs->ty);
  if (type_kind(lbase) == TY_VLA) {
    LLVMValueRef ptr = gen_expr(node->lhs);
    LLVMValueRef idx = gen_ptr_index(node->rhs);
    LLVMValueRef step = gen_ptr_elem_size(lbase);
    LLVMValueRef bytes = LLVMBuildMul(B, idx, step, "vla_add_bytes");
    return LLVMBuildGEP2(B, LLVMInt8TypeInContext(C), ptr, &bytes, 1,
                         "vla_add");
  }
  LLVMValueRef base = gen_expr(node->lhs);
  LLVMValueRef idx = gen_ptr_index(node->rhs);
  return LLVMBuildGEP2(B, ptr_gep_elem_type(lbase), base, &idx, 1, "ptr_add");
}

static LLVMValueRef gen_expr_ptr_diff(BinaryExpr *node) {
  LLVMTypeRef i64 = LLVMInt64TypeInContext(C);
  LLVMValueRef lhs = gen_expr(node->lhs);
  LLVMValueRef rhs = gen_expr(node->rhs);
  LLVMValueRef lhs_int = LLVMBuildPtrToInt(B, lhs, i64, "ptr_diff_lhs");
  LLVMValueRef rhs_int = LLVMBuildPtrToInt(B, rhs, i64, "ptr_diff_rhs");
  // Keep the byte difference signed so lhs < rhs yields a negative result.
  LLVMValueRef bytes = LLVMBuildSub(B, lhs_int, rhs_int, "ptr_diff_bytes");
  LLVMValueRef step = gen_ptr_elem_size(type_base(node->lhs->ty));
  return LLVMBuildSDiv(B, bytes, step, "ptr_diff");
}

static LLVMValueRef gen_expr_ptr_sub(BinaryExpr *node) {
  // Semantics already selected ptrdiff type for pointer-pointer subtraction.
  if (!is_pointer_type(node->base.ty))
    return gen_expr_ptr_diff(node);
  Type *lbase = type_base(node->lhs->ty);
  if (type_kind(lbase) == TY_VLA) {
    LLVMValueRef ptr = gen_expr(node->lhs);
    LLVMValueRef idx = gen_ptr_index(node->rhs);
    LLVMValueRef step = gen_ptr_elem_size(lbase);
    LLVMValueRef bytes = LLVMBuildMul(B, idx, step, "vla_sub_bytes");
    LLVMValueRef neg = LLVMBuildNeg(B, bytes, "vla_sub_neg");
    return LLVMBuildGEP2(B, LLVMInt8TypeInContext(C), ptr, &neg, 1, "vla_sub");
  }
  LLVMValueRef neg = LLVMBuildNeg(B, gen_ptr_index(node->rhs), "ptr_sub_neg");
  return LLVMBuildGEP2(B, ptr_gep_elem_type(lbase), gen_expr(node->lhs), &neg,
                       1, "ptr_sub");
}

static LLVMValueRef gen_expr_add(BinaryExpr *node) {
  if (type_base(node->lhs->ty)) {
    return gen_expr_ptr_add(node);
  } else if (is_flonum(node->base.ty)) {
    return LLVMBuildFAdd(B, gen_expr(node->lhs), gen_expr(node->rhs), "fadd");
  } else {
    return LLVMBuildAdd(B, gen_expr(node->lhs), gen_expr(node->rhs), "add");
  }
}

static LLVMValueRef gen_expr_sub(BinaryExpr *node) {
  if (type_base(node->lhs->ty)) {
    return gen_expr_ptr_sub(node);
  } else if (is_flonum(node->base.ty)) {
    return LLVMBuildFSub(B, gen_expr(node->lhs), gen_expr(node->rhs), "fsub");
  } else {
    return LLVMBuildSub(B, gen_expr(node->lhs), gen_expr(node->rhs), "sub");
  }
}

static LLVMValueRef gen_expr_cmp(BinaryExpr *node) {
  int fop = 0;
  int iop = 0;
  // Pointers compare as unsigned addresses even though is_unsigned(pointer)
  // is false; equality uses the plain direct icmp below.
  bool lhs_is_pointer = is_pointer_type(node->lhs->ty);
  switch (node->base.binary_op) {
  case BO_EQ:
    fop = LLVMRealOEQ;
    iop = LLVMIntEQ;
    break;
  case BO_NE:
    // IEEE 754 NaN != NaN
    fop = LLVMRealUNE;
    iop = LLVMIntNE;
    break;
  case BO_LT:
    fop = LLVMRealOLT;
    if (lhs_is_pointer || is_unsigned(node->lhs->ty))
      iop = LLVMIntULT;
    else
      iop = LLVMIntSLT;
    break;
  case BO_LE:
    fop = LLVMRealOLE;
    if (lhs_is_pointer || is_unsigned(node->lhs->ty))
      iop = LLVMIntULE;
    else
      iop = LLVMIntSLE;
    break;
  }
  LLVMValueRef result = NULL;
  if (is_flonum(node->lhs->ty)) {
    result =
        LLVMBuildFCmp(B, fop, gen_expr(node->lhs), gen_expr(node->rhs), "fcmp");
  } else {
    result =
        LLVMBuildICmp(B, iop, gen_expr(node->lhs), gen_expr(node->rhs), "cmp");
  }

  // We can't use cast here because result has i1 type
  return LLVMBuildZExt(B, result, LLVMInt32TypeInContext(C),
                       "logic_result_zext");
}

static LLVMValueRef gen_expr_sa_ptr(CompoundAssignExpr *node,
                                    LLVMValueRef ptr) {
  BinaryExpr *bin = &node->base;
  Type *lhs_ty = bin->lhs->ty;
  Type *pointee = type_base(node->compute_ty);
  bool sub = bin->base.binary_op == BO_SUB_ASSIGN;
  LLVMValueRef idx = gen_ptr_index(bin->rhs);

  if (is_atomic_type(lhs_ty)) {
    LLVMValueRef step = gen_ptr_elem_size(pointee);
    LLVMValueRef delta = LLVMBuildMul(B, idx, step, "sa_atomic_ptr_bytes");
    if (sub)
      delta = LLVMBuildNeg(B, delta, "sa_atomic_ptr_neg");
    LLVMValueRef old =
        LLVMBuildAtomicRMW(B, LLVMAtomicRMWBinOpAdd, ptr, delta,
                           LLVMAtomicOrderingSequentiallyConsistent, false);
    if (type_quals(bin->lhs->ty) & QUAL_VOLATILE)
      LLVMSetVolatile(old, true);
    LLVMValueRef new_int = LLVMBuildAdd(B, old, delta, "sa_atomic_ptr_new");
    return LLVMBuildIntToPtr(B, new_int, LLVMPointerTypeInContext(C, 0),
                             "sa_atomic_ptr");
  }

  int align = lvalue_align(bin->lhs);
  LLVMValueRef old = load_aligned(lhs_ty, ptr, align);
  LLVMValueRef new_ptr;
  if (type_kind(pointee) == TY_VLA) {
    LLVMValueRef step = gen_ptr_elem_size(pointee);
    LLVMValueRef bytes = LLVMBuildMul(B, idx, step, "sa_vla_bytes");
    if (sub)
      bytes = LLVMBuildNeg(B, bytes, "sa_vla_neg");
    new_ptr = LLVMBuildGEP2(B, LLVMInt8TypeInContext(C), old, &bytes, 1,
                            "sa_vla_ptr");
  } else {
    if (sub)
      idx = LLVMBuildNeg(B, idx, "sa_ptr_neg");
    new_ptr =
        LLVMBuildGEP2(B, ptr_gep_elem_type(pointee), old, &idx, 1, "sa_ptr");
  }
  store_aligned(lhs_ty, ptr, new_ptr, align);
  return new_ptr;
}

static LLVMValueRef gen_expr_sa(CompoundAssignExpr *node) {
  BinaryExpr *bin = &node->base;
  BinaryOp op = bin->base.binary_op;
  Type *lhs_ty = bin->lhs->ty;
  Type *store_ty = bin->base.ty;
  Type *compute_ty = node->compute_ty;
  if (is_atomic_ldouble(lhs_ty))
    error_tok(node->base.base.tok,
              "unsupported atomic long double compound assignment");
  LLVMValueRef ptr = gen_addr(bin->lhs);
  int align = lvalue_align(bin->lhs);

  if ((op == BO_ADD_ASSIGN || op == BO_SUB_ASSIGN) &&
      is_pointer_type(compute_ty))
    return gen_expr_sa_ptr(node, ptr);

  LLVMValueRef rhs = gen_expr(bin->rhs);
  if (op == BO_SHL_ASSIGN || op == BO_SHR_ASSIGN)
    // Align the promoted shift count to the left operand width in IR.
    rhs = cast(rhs, bin->rhs->ty, compute_ty, bin->base.tok);

  if (bin->lhs->kind == ND_MEMBER) {
    MemberExpr *member = as_member_expr(bin->lhs);
    if (member->member->is_bitfield) {
      Member *mem = member->member;
      bool is_vol = type_quals(lhs_ty) & QUAL_VOLATILE;
      LLVMValueRef unit = bf_load_unit(mem, ptr, is_vol, align);
      LLVMValueRef old =
          cast(bf_extract(mem, unit), lhs_ty, compute_ty, bin->base.tok);
      LLVMValueRef new_v = LLVMBuildBinOp(B, sa_op_code(node), old, rhs, "sa");
      LLVMValueRef result = cast(new_v, compute_ty, store_ty, bin->base.tok);
      LLVMValueRef stored =
          bf_store_unit(mem, ptr, unit, result, is_vol, align);
      return bf_extract(mem, stored);
    }
  }

  if (is_atomic_type(lhs_ty)) {
    if (can_use_atomic_rmw(node)) {
      LLVMAtomicRMWBinOp aop;
      switch (op) {
      case BO_ADD_ASSIGN:
        aop = is_flonum(compute_ty) ? LLVMAtomicRMWBinOpFAdd
                                    : LLVMAtomicRMWBinOpAdd;
        break;
      case BO_SUB_ASSIGN:
        aop = is_flonum(compute_ty) ? LLVMAtomicRMWBinOpFSub
                                    : LLVMAtomicRMWBinOpSub;
        break;
      case BO_BITAND_ASSIGN:
        aop = LLVMAtomicRMWBinOpAnd;
        break;
      case BO_BITOR_ASSIGN:
        aop = LLVMAtomicRMWBinOpOr;
        break;
      case BO_BITXOR_ASSIGN:
        aop = LLVMAtomicRMWBinOpXor;
        break;
      default:
        unreachable();
      }
      LLVMValueRef old = LLVMBuildAtomicRMW(
          B, aop, ptr, rhs, LLVMAtomicOrderingSequentiallyConsistent, false);
      if (type_quals(bin->lhs->ty) & QUAL_VOLATILE)
        LLVMSetVolatile(old, true);
      LLVMValueRef new_v =
          LLVMBuildBinOp(B, sa_op_code(node), old, rhs, "sa_atomic");
      return cast(new_v, compute_ty, store_ty, bin->base.tok);
    }
    return build_sa_atomic_rmw(node, ptr, rhs);
  }

  LLVMValueRef old = load_aligned(lhs_ty, ptr, align);
  LLVMValueRef old_v = cast(old, lhs_ty, compute_ty, bin->base.tok);
  LLVMValueRef new_v = LLVMBuildBinOp(B, sa_op_code(node), old_v, rhs, "sa");
  LLVMValueRef result = cast(new_v, compute_ty, store_ty, bin->base.tok);
  store_aligned(lhs_ty, ptr, result, align);
  return result;
}

static LLVMValueRef gen_expr_num(Expr *node) {
  switch (node->ty->kind) {
  case TY_FLOAT:
  case TY_DOUBLE:
  case TY_LDOUBLE: {
    FloatExpr *num = as_float_expr(node);
    return llvm_const_float(num->fval, node->ty);
  }
  default: {
    IntegerExpr *num = as_integer_expr(node);
    return LLVMConstInt(type_convert(node->ty), num->val,
                        !is_unsigned(node->ty));
  }
  }
}

static LLVMValueRef gen_expr_neg(UnaryExpr *node) {
  if (is_flonum(node->base.ty))
    return LLVMBuildFNeg(B, gen_expr(node->lhs), "fneg");
  return LLVMBuildNeg(B, gen_expr(node->lhs), "neg");
}

static LLVMValueRef gen_expr_var(VarExpr *node) {
  Expr *self = &node->base;
  TypeKind kind = type_kind(self->ty);
  if (kind == TY_FUNC || kind == TY_ARRAY || kind == TY_VLA)
    return gen_addr(self);
  return load_aligned(self->ty, gen_addr(self), lvalue_align(self));
}

static LLVMValueRef gen_expr_deref(UnaryExpr *node) {
  TypeKind kind = type_kind(node->base.ty);
  if (kind == TY_FUNC || kind == TY_ARRAY || kind == TY_VLA)
    return gen_expr(node->lhs);
  return load_aligned(node->base.ty, gen_expr(node->lhs),
                      lvalue_align(&node->base));
}

static LLVMValueRef gen_expr_member(MemberExpr *node) {
  TypeKind kind = type_kind(node->base.ty);
  if (kind == TY_FUNC || kind == TY_ARRAY || kind == TY_VLA)
    return gen_addr(&node->base);
  LLVMValueRef ptr = gen_addr(&node->base);
  int align = lvalue_align(&node->base);
  if (node->member->is_bitfield)
    return bf_load(node->member, ptr, align);
  return load_aligned(node->base.ty, ptr, align);
}

static LLVMValueRef gen_expr_stmt_expr(StmtExpr *node) {
  new_block("stmt_expr");
  LLVMValueRef r = NULL;
  for (Stmt *n = node->body; n; n = n->next)
    r = gen_stmt(n);
  llvm_vla_restore(node->vla_restore);
  return r;
}

static LLVMValueRef gen_expr_assign(BinaryExpr *node) {
  LLVMValueRef ptr = gen_addr(node->lhs);
  int align = lvalue_align(node->lhs);
  LLVMValueRef v = gen_expr(node->rhs);
  if (node->lhs->kind == ND_MEMBER) {
    MemberExpr *member = as_member_expr(node->lhs);
    if (member->member->is_bitfield) {
      bf_store(member->member, ptr, v, align);
      return bf_load(member->member, ptr, align);
    }
  }
  if (node->lhs->kind == ND_VLA_PTR) {
    // Store the array address, not an element value; keep slot alignment.
    store(pointer_to(node->lhs->ty->vla.elem), ptr, v);
    return v;
  }
  store_aligned(node->lhs->ty, ptr, v, align);
  // Scalar assignment already yields the converted value; avoid a redundant
  // read.
  if (!is_agg_type(node->lhs->ty))
    return v;
  return load_aligned(node->lhs->ty, ptr, align);
}

static LLVMValueRef gen_expr_not(UnaryExpr *node) {
  LLVMValueRef v = gen_expr(node->lhs);
  v = cmp_ez(v);
  return LLVMBuildZExt(B, v, LLVMInt32TypeInContext(C), "not_ext");
}

static LLVMValueRef gen_expr_label_val(LabelValExpr *node) {
  LLVMBasicBlockRef bb = hashmap_get(&block_labels, node->unique_label);
  if (!bb) {
    bb = LLVMAppendBasicBlockInContext(C, F, node->unique_label);
    hashmap_put(&block_labels, node->unique_label, bb);
  }
  hashmap_put(&func_labels_as_values, node->unique_label, bb);
  return LLVMBlockAddress(F, bb);
}

static int eval_atomic_order(AtomicOrder *order) {
  if (order->value < 0 && order->expr)
    gen_expr(order->expr); // Dynamic order evaluates once; use seq_cst.
  return order->value < 0 ? 5 : order->value;
}

static LLVMAtomicOrdering atomic_llvm_ordering(int order) {
  switch (order) {
  case 0:
    return LLVMAtomicOrderingMonotonic;
  case 1:
  case 2:
    return LLVMAtomicOrderingAcquire;
  case 3:
    return LLVMAtomicOrderingRelease;
  case 4:
    return LLVMAtomicOrderingAcquireRelease;
  default:
    return LLVMAtomicOrderingSequentiallyConsistent;
  }
}

static bool atomic_is_volatile(Type *pointee) {
  return (type_quals(pointee) & QUAL_VOLATILE) != 0;
}

static LLVMValueRef gen_expr_cas(CasExpr *node) {
  Type *target = type_base(node->cas_addr->ty);
  if (type_kind(target) == TY_LDOUBLE)
    error_tok(node->base.tok,
              "unsupported atomic long double compare-and-swap");
  LLVMValueRef ptr = gen_expr(node->cas_addr);
  LLVMValueRef old_ptr = gen_expr(node->cas_old);
  LLVMValueRef new_val = gen_expr(node->cas_new);
  int success_order = eval_atomic_order(&node->order);
  int fail_order = eval_atomic_order(&node->fail_order);
  Type *old_storage = type_base(node->cas_old->ty);
  LLVMValueRef old_val = load(old_storage, old_ptr);
  bool dynamic = node->order.value < 0 || node->fail_order.value < 0;
  LLVMAtomicOrdering success_ordering =
      dynamic ? LLVMAtomicOrderingSequentiallyConsistent
              : atomic_llvm_ordering(success_order);
  LLVMAtomicOrdering fail_ordering =
      dynamic ? LLVMAtomicOrderingSequentiallyConsistent
              : atomic_llvm_ordering(fail_order);
  LLVMValueRef old_bits = build_bitcast_to_integer_type(old_storage, old_val);
  LLVMValueRef new_bits = build_bitcast_to_integer_type(target, new_val);
  LLVMValueRef result = LLVMBuildAtomicCmpXchg(
      B, ptr, old_bits, new_bits, success_ordering, fail_ordering, false);
  LLVMSetWeak(result, node->is_weak);
  if (atomic_is_volatile(target))
    LLVMSetVolatile(result, true);
  LLVMValueRef actual_old_val =
      LLVMBuildExtractValue(B, result, 0, "cas_actual_old");
  LLVMValueRef success = LLVMBuildExtractValue(B, result, 1, "cas_success");
  LLVMValueRef success_ext =
      LLVMBuildZExt(B, success, LLVMInt8TypeInContext(C), "cas_success_ext");
  actual_old_val = build_bitcast_from_integer_type(old_storage, actual_old_val);

  // C11: expected is updated only when the comparison fails.
  LLVMBasicBlockRef fail_bb = LLVMAppendBasicBlockInContext(C, F, "cas_fail");
  LLVMBasicBlockRef merge_bb = LLVMAppendBasicBlockInContext(C, F, "cas_merge");
  LLVMBuildCondBr(B, success, merge_bb, fail_bb);
  LLVMPositionBuilderAtEnd(B, fail_bb);
  store(old_storage, old_ptr, actual_old_val);
  LLVMBuildBr(B, merge_bb);
  LLVMPositionBuilderAtEnd(B, merge_bb);
  return success_ext;
}

static LLVMValueRef gen_expr_atomic_load(AtomicLoadExpr *node) {
  LLVMValueRef ptr = gen_expr(node->lhs);
  Type *pointee = type_base(node->lhs->ty);
  int order = eval_atomic_order(&node->order);
  if (type_kind(pointee) == TY_LDOUBLE)
    return load_atomic_ldouble(pointee, ptr, order);
  LLVMValueRef v = LLVMBuildLoad2(B, type_convert(pointee), ptr, "atomic_load");
  LLVMSetAlignment(v, type_align(pointee));
  LLVMSetOrdering(v, atomic_llvm_ordering(order));
  if (atomic_is_volatile(pointee))
    LLVMSetVolatile(v, true);
  return v;
}

static LLVMValueRef gen_expr_atomic_store(AtomicStoreExpr *node) {
  LLVMValueRef ptr = gen_expr(node->lhs);
  LLVMValueRef v = gen_expr(node->rhs);
  Type *pointee = type_base(node->lhs->ty);
  int order = eval_atomic_order(&node->order);
  if (type_kind(pointee) == TY_LDOUBLE) {
    store_atomic_ldouble(ptr, v, order);
    return NULL;
  }
  LLVMValueRef st = LLVMBuildStore(B, v, ptr);
  LLVMSetAlignment(st, type_align(pointee));
  LLVMSetOrdering(st, atomic_llvm_ordering(order));
  if (atomic_is_volatile(pointee))
    LLVMSetVolatile(st, true);
  return NULL;
}

static LLVMValueRef gen_expr_atomic_fence(AtomicFenceExpr *node) {
  int order = eval_atomic_order(&node->order);
  if (order == 0)
    return NULL; // Relaxed fence emits no IR.
  LLVMBuildFence(B, atomic_llvm_ordering(order), node->is_signal, "");
  return NULL;
}

static LLVMValueRef gen_expr_exchange(ExchExpr *node) {
  // sema_atomic_exchange already stores the unqualified value type.
  Type *storage = node->base.ty;
  if (type_kind(storage) == TY_LDOUBLE)
    error_tok(node->base.tok, "unsupported atomic long double exchange");
  LLVMValueRef ptr = gen_expr(node->lhs);
  LLVMValueRef new_val = gen_expr(node->rhs);
  int order = eval_atomic_order(&node->order);
  LLVMValueRef operand = build_bitcast_to_integer_type(storage, new_val);
  LLVMValueRef old = LLVMBuildAtomicRMW(B, LLVMAtomicRMWBinOpXchg, ptr, operand,
                                        atomic_llvm_ordering(order), false);
  if (atomic_is_volatile(type_base(node->lhs->ty)))
    LLVMSetVolatile(old, true);
  return build_bitcast_from_integer_type(storage, old);
}

static LLVMValueRef gen_expr_atomic_fetch(AtomicFetchExpr *node) {
  LLVMValueRef ptr = gen_expr(node->lhs);
  Type *storage = type_base(node->lhs->ty);
  bool is_pointer = type_kind(storage) == TY_PTR;
  LLVMAtomicRMWBinOp op;
  LLVMValueRef operand;

  if (is_pointer) {
    // Scale a ptrdiff_t offset by the element bytes, including runtime VLAs.
    LLVMValueRef idx = gen_expr(node->rhs);
    LLVMValueRef step = gen_ptr_elem_size(type_base(storage));
    operand = LLVMBuildMul(B, idx, step, "atomic_fetch_ptr_bytes");
    if (node->base.binary_op == BO_SUB)
      operand = LLVMBuildNeg(B, operand, "atomic_fetch_ptr_neg");
    op = LLVMAtomicRMWBinOpAdd;
  } else {
    operand = gen_expr(node->rhs);
    switch (node->base.binary_op) {
    case BO_ADD:
      op = LLVMAtomicRMWBinOpAdd;
      break;
    case BO_SUB:
      op = LLVMAtomicRMWBinOpSub;
      break;
    case BO_BITAND:
      op = LLVMAtomicRMWBinOpAnd;
      break;
    case BO_BITOR:
      op = LLVMAtomicRMWBinOpOr;
      break;
    case BO_BITXOR:
      op = LLVMAtomicRMWBinOpXor;
      break;
    default:
      unreachable();
    }
  }

  int order = eval_atomic_order(&node->order);
  LLVMValueRef old = LLVMBuildAtomicRMW(B, op, ptr, operand,
                                        atomic_llvm_ordering(order), false);
  if (atomic_is_volatile(type_base(node->lhs->ty)))
    LLVMSetVolatile(old, true);
  if (is_pointer)
    return LLVMBuildIntToPtr(B, old, LLVMPointerTypeInContext(C, 0),
                             "atomic_fetch_ptr");
  return old;
}

static LLVMValueRef gen_expr_mul(BinaryExpr *node) {
  if (is_flonum(node->base.ty))
    return LLVMBuildFMul(B, gen_expr(node->lhs), gen_expr(node->rhs), "fmul");
  return LLVMBuildMul(B, gen_expr(node->lhs), gen_expr(node->rhs), "mul");
}

static LLVMValueRef gen_expr_div(BinaryExpr *node) {
  if (is_flonum(node->base.ty))
    return LLVMBuildFDiv(B, gen_expr(node->lhs), gen_expr(node->rhs), "fdiv");
  if (is_unsigned(node->base.ty))
    return LLVMBuildUDiv(B, gen_expr(node->lhs), gen_expr(node->rhs), "udiv");
  return LLVMBuildSDiv(B, gen_expr(node->lhs), gen_expr(node->rhs), "sdiv");
}

static LLVMValueRef gen_expr_mod(BinaryExpr *node) {
  assert(is_integer(node->base.ty));
  if (is_unsigned(node->base.ty))
    return LLVMBuildURem(B, gen_expr(node->lhs), gen_expr(node->rhs), "umod");
  return LLVMBuildSRem(B, gen_expr(node->lhs), gen_expr(node->rhs), "smod");
}

static LLVMValueRef gen_expr_bitand(BinaryExpr *node) {
  assert(is_integer(node->base.ty));
  return LLVMBuildAnd(B, gen_expr(node->lhs), gen_expr(node->rhs), "bitand");
}

static LLVMValueRef gen_expr_bitor(BinaryExpr *node) {
  assert(is_integer(node->base.ty));
  return LLVMBuildOr(B, gen_expr(node->lhs), gen_expr(node->rhs), "bitor");
}

static LLVMValueRef gen_expr_bitxor(BinaryExpr *node) {
  assert(is_integer(node->base.ty));
  return LLVMBuildXor(B, gen_expr(node->lhs), gen_expr(node->rhs), "bitxor");
}

static LLVMValueRef gen_expr_shl(BinaryExpr *node) {
  LLVMValueRef rhs = gen_expr(node->rhs);
  // The right operand is promoted independently in C; align its LLVM width.
  rhs = cast(rhs, node->rhs->ty, node->base.ty, node->base.tok);
  return LLVMBuildShl(B, gen_expr(node->lhs), rhs, "shl");
}

static LLVMValueRef gen_expr_shr(BinaryExpr *node) {
  LLVMValueRef rhs = gen_expr(node->rhs);
  rhs = cast(rhs, node->rhs->ty, node->base.ty, node->base.tok);
  if (is_unsigned(node->base.ty))
    return LLVMBuildLShr(B, gen_expr(node->lhs), rhs, "lshr");
  return LLVMBuildAShr(B, gen_expr(node->lhs), rhs, "ashr");
}

static LLVMValueRef gen_expr_binary(BinaryExpr *node) {
  switch (node->base.binary_op) {
  case BO_COMMA:
    gen_expr(node->lhs);
    return gen_expr(node->rhs);
  case BO_ASSIGN:
    return gen_expr_assign(node);
  case BO_LOGAND:
    return logic_short_circuit(node, true);
  case BO_LOGOR:
    return logic_short_circuit(node, false);
  case BO_ADD:
    return gen_expr_add(node);
  case BO_SUB:
    return gen_expr_sub(node);
  case BO_MUL:
    return gen_expr_mul(node);
  case BO_DIV:
    return gen_expr_div(node);
  case BO_MOD:
    return gen_expr_mod(node);
  case BO_BITAND:
    return gen_expr_bitand(node);
  case BO_BITOR:
    return gen_expr_bitor(node);
  case BO_BITXOR:
    return gen_expr_bitxor(node);
  case BO_EQ:
  case BO_NE:
  case BO_LT:
  case BO_LE:
    return gen_expr_cmp(node);
  case BO_SHL:
    return gen_expr_shl(node);
  case BO_SHR:
    return gen_expr_shr(node);
  default:
    unreachable();
  }
}

static LLVMValueRef gen_expr_unary(UnaryExpr *node) {
  switch (node->base.unary_op) {
  case UO_NEG:
    return gen_expr_neg(node);
  case UO_BITNOT: {
    LLVMValueRef v = gen_expr(node->lhs);
    return LLVMBuildNot(B, v, "bitnot");
  }
  case UO_NOT:
    return gen_expr_not(node);
  case UO_ADDR:
    return gen_addr(node->lhs);
  case UO_DEREF:
    return gen_expr_deref(node);
  case UO_POST_INC:
    return gen_expr_post_inc_dec(node, true);
  case UO_POST_DEC:
    return gen_expr_post_inc_dec(node, false);
  default:
    unreachable();
  }
}

static LLVMValueRef gen_expr(Expr *node) {
  switch (node->kind) {
  case ND_NULL_EXPR: {
    return NULL;
  }
  case ND_NUM: {
    return gen_expr_num(node);
  }
  case ND_UNARY: {
    UnaryExpr *unary = as_unary_expr(node);
    return gen_expr_unary(unary);
  }
  case ND_BINARY: {
    if (is_compound_assign_op(node->binary_op))
      return gen_expr_sa(as_compound_assign_expr(node));
    BinaryExpr *binary = as_binary_expr(node);
    return gen_expr_binary(binary);
  }
  case ND_CAST: {
    CastExpr *cast_node = as_cast_expr(node);
    // Lvalue reads and array/function decays reuse the operand's own path.
    switch (cast_node->base.cast_kind) {
    case CAST_ARRAY_TO_POINTER:
    case CAST_FUNCTION_TO_POINTER:
    case CAST_LVALUE_TO_RVALUE:
      return gen_expr(cast_node->lhs);
    default:
      return cast(gen_expr(cast_node->lhs), cast_node->lhs->ty,
                  cast_node->base.ty, cast_node->base.tok);
    }
  }
  case ND_VAR: {
    VarExpr *var = as_var_expr(node);
    return gen_expr_var(var);
  }
  case ND_MEMBER: {
    MemberExpr *member = as_member_expr(node);
    return gen_expr_member(member);
  }
  case ND_STMT_EXPR: {
    StmtExpr *stmt_expr = as_stmt_expr(node);
    return gen_expr_stmt_expr(stmt_expr);
  }
  case ND_MEMZERO: {
    MemzeroExpr *memzero = as_memzero_expr(node);
    assert(memzero->var->codegen_data);
    llvm_memset((LLVMValueRef)memzero->var->codegen_data, 0,
                type_size(memzero->var->ty));
    return NULL;
  }
  case ND_COND: {
    CondExpr *cond = as_cond_expr(node);
    return gen_expr_cond(cond);
  }
  case ND_ALLOCA: {
    AllocaExpr *alloca = as_alloca_expr(node);
    LLVMValueRef sz = gen_expr(alloca->lhs);
    if (alloca->vla && !skip_vla_restore)
      alloca->vla->save = (intptr_t)llvm_stack_save();
    return LLVMBuildArrayAlloca(B, LLVMInt8TypeInContext(C), sz,
                                "builtin_alloca");
  }
  case ND_FRAME_ADDRESS: {
    LLVMValueRef level = LLVMConstInt(LLVMInt32TypeInContext(C), 0, false);
    return llvm_intrinsic("llvm.frameaddress", LLVMPointerTypeInContext(C, 0),
                          &level, 1, "frameaddress");
  }
  case ND_EXPECT: {
    ExpectExpr *expect = as_expect_expr(node);
    int64_t folded;
    if (try_fold_integer(node, &folded))
      return LLVMConstInt(type_convert(node->ty), folded,
                          !is_unsigned(node->ty));
    // Nonconstant expect still evaluates both operands in order at -O0.
    LLVMValueRef value = gen_expr(expect->value);
    LLVMValueRef expected = gen_expr(expect->expected);
    if (!LLVMIsAConstantInt(expected))
      return value;
    LLVMValueRef args[] = {value, expected};
    return llvm_intrinsic("llvm.expect", LLVMTypeOf(value), args, 2, "expect");
  }
  case ND_BIT_COUNT: {
    BitCountExpr *bit_count = as_bit_count_expr(node);
    int64_t folded;
    if (try_fold_integer(node, &folded))
      return LLVMConstInt(type_convert(node->ty), folded,
                          !is_unsigned(node->ty));
    LLVMValueRef arg = gen_expr(bit_count->arg);
    LLVMValueRef zero_poison = LLVMConstInt(LLVMInt1TypeInContext(C), 1, false);
    LLVMValueRef args[] = {arg, zero_poison};
    LLVMValueRef count = llvm_intrinsic(
        bit_count->trailing ? "llvm.cttz" : "llvm.ctlz", LLVMTypeOf(arg), args,
        2, bit_count->trailing ? "cttz" : "ctlz");
    if (LLVMTypeOf(count) != type_convert(node->ty))
      count = LLVMBuildTrunc(B, count, type_convert(node->ty), "bit_count");
    return count;
  }
  case ND_FUNCALL: {
    FuncallExpr *call = as_funcall_expr(node);
    assert(is_pointer_type(call->lhs->ty));
    return gen_expr_funcall(call);
  }
  case ND_LABEL_VAL: {
    LabelValExpr *label = as_label_val_expr(node);
    return gen_expr_label_val(label);
  }
  case ND_EXCH: {
    ExchExpr *exch = as_exch_expr(node);
    return gen_expr_exchange(exch);
  }
  case ND_CAS: {
    CasExpr *cas = as_cas_expr(node);
    return gen_expr_cas(cas);
  }
  case ND_ATOMIC_FETCH: {
    return gen_expr_atomic_fetch(as_atomic_fetch_expr(node));
  }
  case ND_ATOMIC_LOAD: {
    return gen_expr_atomic_load(as_atomic_load_expr(node));
  }
  case ND_ATOMIC_STORE: {
    return gen_expr_atomic_store(as_atomic_store_expr(node));
  }
  case ND_ATOMIC_FENCE: {
    return gen_expr_atomic_fence(as_atomic_fence_expr(node));
  }
  case ND_VA_ARG: {
    return gen_expr_va_arg(as_va_arg_expr(node));
  }
  case ND_VA_START: {
    VaStartExpr *va = as_va_start_expr(node);
    llvm_va_start(gen_expr(va->lhs));
    return NULL;
  }
  case ND_VA_END: {
    VaEndExpr *va = as_va_end_expr(node);
    llvm_va_end(gen_expr(va->lhs));
    return NULL;
  }
  case ND_VA_COPY: {
    VaCopyExpr *va = as_va_copy_expr(node);
    llvm_va_copy(gen_expr(va->lhs), gen_expr(va->rhs));
    return NULL;
  }
  case ND__SEQ: {
    SeqExpr *seq = as_seq_expr(node);
    LLVMValueRef r = NULL;
    for (size_t idx = 0; idx < seq->_seq->len; idx++) {
      Expr *n = seq->_seq->data[idx];
      r = gen_expr(n);
    }
    return r;
  }
  }
  error_tok(node->tok, "invalid expression");
}

static LLVMValueRef gen_stmt(Stmt *node) {
  switch (node->kind) {
  case ND_BLOCK: {
    BlockStmt *stmt = as_block_stmt(node);
    new_block("block");
    for (Stmt *n = stmt->body; n; n = n->next)
      gen_stmt(n);
    llvm_vla_restore(stmt->vla_restore);
    return NULL;
  }
  case ND_RETURN: {
    ReturnStmt *stmt = as_return_stmt(node);
    new_block("return");
    // VLA stack frames are released by the function epilogue on return.
    if (!stmt->expr) {
      // return;
      LLVMBuildRetVoid(B);
      return NULL;
    }
    if (is_agg_type(stmt->expr->ty)) {
      ABIReturnDecision ret = decide_abi_return(stmt->expr->ty);
      LLVMValueRef v = gen_expr(stmt->expr);
      if (ret.kind == ABI_RET_SRET) {
        store(stmt->expr->ty, LLVMGetParam(F, 0), v);
        LLVMBuildRetVoid(B);
        return NULL;
      }
      if (ret.kind == ABI_RET_COERCED)
        v = coerce_value(v, stmt->expr->ty, ret.llvm_ty);
      LLVMBuildRet(B, v);
      return NULL;
    }
    LLVMValueRef ret = gen_expr(stmt->expr);
    if (stmt->expr->ty->kind == TY_VOID) {
      LLVMBuildRetVoid(B);
    } else {
      LLVMBuildRet(B, ret);
    }
    return NULL;
  }
  case ND_EXPR_STMT: {
    ExprStmt *stmt = as_expr_stmt(node);
    new_block("expr_stmt");
    return gen_expr(stmt->expr);
  }
  case ND_IF: {
    IfStmt *stmt = as_if_stmt(node);
    new_block("if");
    LLVMValueRef cond = gen_expr(stmt->cond);
    cond = cmp_nz(cond);
    LLVMBasicBlockRef bb_then = LLVMAppendBasicBlockInContext(C, F, "if_then");
    LLVMBasicBlockRef bb_else = LLVMAppendBasicBlockInContext(C, F, "if_else");
    LLVMBasicBlockRef bb_merge =
        LLVMAppendBasicBlockInContext(C, F, "if_merge");
    LLVMBuildCondBr(B, cond, bb_then, bb_else);
    LLVMPositionBuilderAtEnd(B, bb_then);
    gen_stmt(stmt->then);
    llvm_build_terminator_br(bb_merge);
    LLVMPositionBuilderAtEnd(B, bb_else);
    if (stmt->_else) {
      gen_stmt(stmt->_else);
    }
    llvm_build_terminator_br(bb_merge);
    LLVMPositionBuilderAtEnd(B, bb_merge);
    return NULL;
  }
  case ND_FOR: {
    ForStmt *stmt = as_for_stmt(node);
    new_block("for");

    LLVMBasicBlockRef bb_merge =
        LLVMAppendBasicBlockInContext(C, F, "for_merge");
    LLVMBasicBlockRef bb_cond = LLVMAppendBasicBlockInContext(C, F, "for_cond");
    LLVMBasicBlockRef bb_body = LLVMAppendBasicBlockInContext(C, F, "for_body");
    LLVMBasicBlockRef bb_inc = LLVMAppendBasicBlockInContext(C, F, "for_inc");
    hashmap_put(&block_labels, stmt->break_label, bb_merge);
    hashmap_put(&block_labels, stmt->cont_label, bb_inc);
    if (stmt->init) {
      gen_stmt(stmt->init);
    }
    llvm_build_terminator_br(bb_cond);
    LLVMPositionBuilderAtEnd(B, bb_cond);
    if (stmt->cond) {
      LLVMValueRef cond = gen_expr(stmt->cond);
      cond = cmp_nz(cond);
      LLVMBuildCondBr(B, cond, bb_body, bb_merge);
    } else {
      llvm_build_terminator_br(bb_body);
    }
    LLVMPositionBuilderAtEnd(B, bb_body);
    gen_stmt(stmt->then);
    llvm_build_terminator_br(bb_inc);
    LLVMPositionBuilderAtEnd(B, bb_inc);

    if (stmt->inc)
      gen_expr(stmt->inc);
    llvm_build_terminator_br(bb_cond);

    LLVMPositionBuilderAtEnd(B, bb_merge);
    llvm_vla_restore(stmt->vla_restore);
    return NULL;
  }
  case ND_DO: {
    DoStmt *stmt = as_do_stmt(node);
    new_block("do");
    LLVMBasicBlockRef bb_body = LLVMAppendBasicBlockInContext(C, F, "do_body");
    LLVMBasicBlockRef bb_cond = LLVMAppendBasicBlockInContext(C, F, "do_cond");
    LLVMBasicBlockRef bb_merge =
        LLVMAppendBasicBlockInContext(C, F, "do_merge");
    hashmap_put(&block_labels, stmt->break_label, bb_merge);
    hashmap_put(&block_labels, stmt->cont_label, bb_cond);
    llvm_build_terminator_br(bb_body);
    LLVMPositionBuilderAtEnd(B, bb_body);
    gen_stmt(stmt->then);
    llvm_build_terminator_br(bb_cond);
    LLVMPositionBuilderAtEnd(B, bb_cond);
    LLVMValueRef cond = gen_expr(stmt->cond);
    cond = cmp_nz(cond);
    LLVMBuildCondBr(B, cond, bb_body, bb_merge);
    LLVMPositionBuilderAtEnd(B, bb_merge);
    return NULL;
  }
  case ND_LABEL: {
    LabelStmt *stmt = as_label_stmt(node);
    new_block("labeled_stmt");
    LLVMBasicBlockRef bb = hashmap_get(&block_labels, stmt->unique_label);
    if (!bb) {
      // if bb exists, goto statement create this before.
      // we just reuse this, or we  create a new one
      bb = LLVMAppendBasicBlockInContext(C, F, stmt->unique_label);
      hashmap_put(&block_labels, stmt->unique_label, bb);
    }
    llvm_build_terminator_br(bb);
    LLVMPositionBuilderAtEnd(B, bb);
    return gen_stmt(stmt->stmt);
  }
  case ND_GOTO: {
    GotoStmt *stmt = as_goto_stmt(node);
    new_block("goto");
    llvm_vla_restore(stmt->vla_restore);

    LLVMBasicBlockRef bb = hashmap_get(&block_labels, stmt->unique_label);
    if (!bb) {
      // if bb exists, labeled statement create this before.
      // we just reuse this, or we  create a new one
      bb = LLVMAppendBasicBlockInContext(C, F, stmt->unique_label);
      hashmap_put(&block_labels, stmt->unique_label, bb);
    }
    llvm_build_terminator_br(bb);
    // we keep current Builder position because the later code is
    // not necessary just like those ir after br in same block.
    return NULL;
  }
  case ND_SWITCH: {
    SwitchStmt *stmt = as_switch_stmt(node);
    new_block("switch");
    LLVMBasicBlockRef bb_after =
        LLVMAppendBasicBlockInContext(C, F, "switch_after");
    assert(stmt->break_label);
    hashmap_put(&block_labels, stmt->break_label, bb_after);
    LLVMBasicBlockRef bb_body =
        LLVMAppendBasicBlockInContext(C, F, "switch_body");
    LLVMBasicBlockRef bb_cond =
        LLVMAppendBasicBlockInContext(C, F, "switch_cond");
    llvm_build_terminator_br(bb_cond);
    LLVMPositionBuilderAtEnd(B, bb_body);
    gen_stmt(stmt->then);
    llvm_build_terminator_br(bb_after);
    LLVMPositionBuilderAtEnd(B, bb_cond);
    gen_switch_dispatch(stmt, bb_after);
    LLVMPositionBuilderAtEnd(B, bb_after);
    return NULL;
  }
  case ND_CASE: {
    CaseStmt *stmt = as_case_stmt(node);
    LLVMBasicBlockRef bb = LLVMAppendBasicBlockInContext(C, F, "case");
    hashmap_put(&block_labels, stmt->label, bb);
    llvm_build_terminator_br(bb);
    LLVMPositionBuilderAtEnd(B, bb);
    gen_stmt(stmt->stmt);

    return NULL;
  }
  case ND_GOTO_EXPR: {
    GotoExprStmt *stmt = as_goto_expr_stmt(node);
    LLVMValueRef addr = gen_expr(stmt->expr);
    LLVMValueRef indirect_br =
        LLVMBuildIndirectBr(B, addr, func_labels_as_values.used);
    hashmap_foreach(&func_labels_as_values, L) {
      assert(L->val);
      LLVMAddDestination(indirect_br, L->val);
    }
    return NULL;
  }
  case ND_ASM: {
    AsmStmt *stmt = as_asm_stmt(node);
    // TODO: full gnu asm support
    // escape $ to $$
    int len = strlen(stmt->asm_str);
    int new_len = 0;
    for (int i = 0; i < len; i++) {
      if (stmt->asm_str[i] == '$')
        new_len++;
      new_len++;
    }
    char *escaped = calloc(new_len + 1, sizeof(char));
    int j = 0;
    for (int i = 0; i < len; i++) {
      if (stmt->asm_str[i] == '$')
        escaped[j++] = '$';
      escaped[j++] = stmt->asm_str[i];
    }

    LLVMTypeRef void_ty = LLVMVoidTypeInContext(C);
    LLVMTypeRef func_type = LLVMFunctionType(void_ty, NULL, 0, 0);
    LLVMValueRef inline_asm =
        LLVMGetInlineAsm(func_type, escaped, new_len, "", 0, true, false,
                         LLVMInlineAsmDialectATT, false);
    free(escaped);
    LLVMBuildCall2(B, func_type, inline_asm, NULL, 0, "");
    return NULL;
  }
  default:
    unreachable();
  }
}

static void gen_switch_dispatch(SwitchStmt *node,
                                LLVMBasicBlockRef switch_after) {
  LLVMValueRef v = gen_expr(node->cond);
  LLVMTypeRef cond_ty = LLVMTypeOf(v);
  LLVMBasicBlockRef bb_dispatch = LLVMGetInsertBlock(B);

  // Singletons use an LLVM switch; GNU ranges are prepended as fallback checks.
  LLVMBasicBlockRef bb_fallback =
      node->default_case ? hashmap_get(&block_labels, node->default_case->label)
                         : switch_after;
  assert(bb_fallback);
  LLVMBasicBlockRef bb_ranges = bb_fallback;
  unsigned singleton_count = 0;

  for (CaseStmt *n = node->case_next; n; n = n->case_next) {
    if (n->begin == n->end) {
      singleton_count++;
      continue;
    }
    LLVMBasicBlockRef bb_case = hashmap_get(&block_labels, n->label);
    assert(bb_case);
    LLVMBasicBlockRef bb_check =
        LLVMAppendBasicBlockInContext(C, F, "switch_range");
    LLVMPositionBuilderAtEnd(B, bb_check);
    // gnu ext: case range; unsigned subtraction wraps in the control type.
    LLVMValueRef sub = LLVMBuildSub(
        B, v, LLVMConstInt(cond_ty, n->begin, false), "switch_range_sub");
    LLVMValueRef cmp = LLVMBuildICmp(
        B, LLVMIntULE, sub, LLVMConstInt(cond_ty, n->end - n->begin, false),
        "switch_range_cmp");
    LLVMBuildCondBr(B, cmp, bb_case, bb_ranges);
    bb_ranges = bb_check;
  }

  LLVMPositionBuilderAtEnd(B, bb_dispatch);
  if (singleton_count == 0) {
    llvm_build_terminator_br(bb_ranges);
    return;
  }

  LLVMValueRef sw = LLVMBuildSwitch(B, v, bb_ranges, singleton_count);
  for (CaseStmt *n = node->case_next; n; n = n->case_next) {
    if (n->begin != n->end)
      continue;
    LLVMBasicBlockRef bb_case = hashmap_get(&block_labels, n->label);
    assert(bb_case);
    LLVMAddCase(sw, LLVMConstInt(cond_ty, n->begin, false), bb_case);
  }
}

// check whether this function declared agg argument or return agg type
static bool is_function_agg_declare(Obj *var) {
  if (var->kind != OBJ_FUNCTION) {
    return false;
  }

  if (is_agg_type(var->ty->func.ret)) {
    return true;
  }

  for (int i = 0; i < var->ty->func.count; i++) {
    if (is_agg_type(var->ty->func.params[i]))
      return true;
  }
  return false;
}

// this function will not modify var->codegen_data,instead this function just
// return the LLVMValueRef and codegen_global_declare will do it.
static LLVMValueRef declare_agg_function(Obj *var) {
  assert(var->kind == OBJ_FUNCTION);
  Type *ty = var->ty;

  LLVMValueRef func =
      LLVMAddFunction(M, get_var_real_name(var), type_convert(ty));

  // attach 'sret' and 'byval' labels
  LLVMAttributeIndex params_idx = 1;
  ABIReturnDecision ret = decide_abi_return(ty->func.ret);
  bool has_sret = ret.kind == ABI_RET_SRET;
  if (has_sret)
    add_sret_attr(func, params_idx++, ty->func.ret, ret.align, false);

  ABIRegCounts available = {has_sret ? 5 : 6, 8};
  for (int i = 0; i < ty->func.count; i++) {
    ABIArgDecision d = decide_abi_arg(&available, ty->func.params[i]);
    add_byval_attrs(func, params_idx++, d, false);
  }
  return func;
}

static void codegen_alloca_function_local_argument(Function *fn,
                                                   bool has_sret) {
  for (int i = 0; i < fn->param_count; i++) {
    Obj *p = fn->locals.data[i];
    // The hidden sret pointer is an ABI-only LLVM parameter, not a local.
    LLVMValueRef arg = LLVMGetParam(F, i + (has_sret ? 1 : 0));
    Type *alloc_ty =
        p->ty->kind == TY_VLA ? pointer_to(p->ty->vla.elem) : p->ty;
    if (is_agg_type(p->ty) &&
        LLVMGetTypeKind(LLVMTypeOf(arg)) == LLVMPointerTypeKind) {
      // byval already provides a writable copy.
      // https://releases.llvm.org/19.1.0/docs/LangRef.html#parameter-attributes
      p->codegen_data = (intptr_t)arg;
      continue;
    }
    if (is_agg_type(p->ty))
      arg = uncoerce_value(arg, p->ty);
    LLVMValueRef arg_vr =
        llvm_build_alloca_at_entry(type_convert(alloc_ty), p->name);
    LLVMSetAlignment(arg_vr, MAX(obj_align(p), type_align(alloc_ty)));
    store(alloc_ty, arg_vr, arg);
    p->codegen_data = (intptr_t)arg_vr;
  }
}

static void alloca_function_local_variable(Function *fn) {
  for (int i = fn->param_count; i < fn->locals.len; i++) {
    Obj *local_var = fn->locals.data[i];
    Type *alloc_ty = local_var->ty->kind == TY_VLA
                         ? pointer_to(local_var->ty->vla.elem)
                         : local_var->ty;
    LLVMValueRef lv =
        llvm_build_alloca_at_entry(type_convert(alloc_ty), local_var->name);
    LLVMSetAlignment(lv, MAX(obj_align(local_var), type_align(alloc_ty)));
    local_var->codegen_data = (intptr_t)lv;
  }
}

static void build_function_default_return(Obj *var) {
  if (!LLVMGetBasicBlockTerminator(LLVMGetInsertBlock(B))) {
    if (var->is_noreturn) {
      LLVMBuildUnreachable(B);
      return;
    }
    // If there isn't any terminator(return) in the last BB, create a new one
    ABIReturnDecision ret = decide_abi_return(var->ty->func.ret);
    if (var->ty->func.ret->kind == TY_VOID || ret.kind == ABI_RET_SRET) {
      LLVMBuildRetVoid(B);
    } else {
      LLVMBuildRet(B, LLVMConstNull(ret.llvm_ty));
    }
  }
}

static void restore_function_labels(LLVMValueRef fn) {
  // Restore labels for the current function from block_labels
  hashmap_clear(&func_labels_as_values);
  hashmap_foreach(&block_labels, entry) {
    LLVMBasicBlockRef bb = (LLVMBasicBlockRef)entry->val;
    if (LLVMGetBasicBlockParent(bb) == fn) {
      hashmap_put(&func_labels_as_values, entry->key, bb);
    }
  }
}

static void build_function_body(Obj *var) {
  Function *fn = var->fn;
  assert(fn);
  F = (LLVMValueRef)var->codegen_data;
  assert(F);
  skip_vla_restore = fn->disable_vla_restore;
  // Restore labels for the current function that were created during global
  // initialization
  // e.g. static void *p[]={&&l1,&&l2,&&l3};
  restore_function_labels(F);
  // prologue
  LLVMBasicBlockRef entry = LLVMGetFirstBasicBlock(F);
  assert(entry);
  LLVMPositionBuilderAtEnd(B, entry);
  bool has_sret = decide_abi_return(var->ty->func.ret).kind == ABI_RET_SRET;
  codegen_alloca_function_local_argument(fn, has_sret);
  alloca_function_local_variable(fn);
  gen_stmt(fn->body);
  build_function_default_return(var);
  F = NULL;
  skip_vla_restore = false;
  hashmap_clear(&func_labels_as_values);
}

// stage 1. Only declare global variable to avoid dependency order
// problem.
// Recurisvely declare them in reversed order, so that the codegen result will
// keep a same order as source code
static void codegen_global_declare(Obj *var) {
  if (!var)
    return;
  codegen_global_declare(var->next);

  if (!var->is_live)
    return;

  LLVMValueRef vr = NULL;
  if (var->kind == OBJ_FUNCTION) {
    if (is_function_agg_declare(var)) {
      // So here we should not use the type_convert to build llvm function
      // declaration because we can't use it to solve agg param/return type
      vr = declare_agg_function(var);
    } else {
      LLVMTypeRef ty = type_convert(var->ty);
      vr = LLVMAddFunction(M, get_var_real_name(var), ty);
    }
    if (var->is_definition && !should_skip_inline_definition(var)) {
      // create entry block early to avoid some blocks that created in global
      // declare process be the first block. e.g. int F(){ static void
      // *p[]={&&v41,&&v42,&&v43}; int i=0; goto *p[0]; v41:i++; v42:i++;
      // v43:i++; i;
      // }
      // it will create v41, v42, v43 block in global declare process and if
      // there isn't entry block those block will be the first block
      LLVMAppendBasicBlockInContext(C, vr, "entry");
    }
  } else {
    LLVMTypeRef ty = type_convert(var->ty);
    vr = LLVMAddGlobal(M, ty, get_var_real_name(var));
  }
  llvm_set_value_attr(var, vr);
  var->codegen_data = (intptr_t)vr;
}

// stage 2. initialize global variable. Returns whether any emitted function
// definition uses always_inline, so the always-inline pass only runs when
// needed.
static bool codegen_global_init(Obj *prog) {
  bool has_always_inline = false;
  for (Obj *var = prog; var; var = var->next) {
    if (!var->is_live) {
      continue;
    }
    if (var->kind == OBJ_GLOBAL) {
      LLVMValueRef old_v = (LLVMValueRef)var->codegen_data;
      assert(old_v);
      if (var->init) {
        // Flexible array initializers may carry trailing storage in init->ty
        // while var->ty keeps the declared object type.
        Type *init_ty_src = var->init->ty;
        LLVMValueRef init_val =
            contains_custom_storage(init_ty_src)
                ? init_storage_global(init_ty_src, var->init)
                : init_global_data(init_ty_src, var->init);
        LLVMTypeRef init_ty = LLVMTypeOf(init_val);
        LLVMTypeRef declared_ty = type_convert(var->ty);
        if (init_ty != declared_ty) {
          // create a new variable with new specific type
          LLVMValueRef new_v = LLVMAddGlobal(M, init_ty, "");
          LLVMSetInitializer(new_v, init_val);

          // copy attribute
          llvm_set_value_attr(var, new_v);

          // update reference in llvm system
          LLVMReplaceAllUsesWith(old_v, new_v);

          LLVMDeleteGlobal(old_v);
          // Re-set the name after deleting old_v so the symbol
          // has the correct name (not e.g. "v.1").
          LLVMSetValueName(new_v, get_var_real_name(var));
          // update reference in our system
          var->codegen_data = (intptr_t)new_v;
        } else {
          LLVMSetInitializer(old_v, init_val);
        }
      } else {
        if (var->is_definition)
          LLVMSetInitializer(old_v, LLVMConstNull(type_convert(var->ty)));
      }
      continue;
    }
    if (var->kind == OBJ_FUNCTION && var->is_definition &&
        !should_skip_inline_definition(var)) {
      build_function_body(var);
      if (var->inline_policy == INLINE_ALWAYS)
        has_always_inline = true;
      continue;
    }
  }
  return has_always_inline;
}

static void run_always_inline_pass(LLVMTargetMachineRef T) {
  LLVMPassBuilderOptionsRef options = LLVMCreatePassBuilderOptions();
  LLVMErrorRef err = LLVMRunPasses(M, "always-inline", T, options);
  LLVMDisposePassBuilderOptions(options);
  if (err) {
    char *msg = LLVMGetErrorMessage(err);
    char *detail = format("%s", msg);
    LLVMDisposeErrorMessage(msg);
    error("LLVM always-inline pass failed: %s", detail);
  }
}

void codegen(TranslationUnit *tu, FILE *out, bool gen_asm) {
  C = LLVMContextCreate();
  char *module_id = opt_cc1_filename ?: "<unknown>";
  M = LLVMModuleCreateWithNameInContext(module_id, C);

  LLVMInitializeNativeTarget();
  LLVMInitializeNativeAsmPrinter();
  LLVMInitializeNativeAsmParser();

  char *triple = LLVMGetDefaultTargetTriple();

  LLVMTargetRef target = NULL;
  char *err = NULL;
  if (LLVMGetTargetFromTriple(triple, &target, &err)) {
    error("LLVM backend failed to get target machine from triple: %s", err);
  }

  LLVMTargetMachineRef T = LLVMCreateTargetMachine(
      target, triple, "generic", "", LLVMCodeGenLevelDefault,
      opt_fpic ? LLVMRelocPIC : LLVMRelocStatic, LLVMCodeModelSmall);

  // Standalone opt needs the target data layout for the same alignment.
  LLVMSetTarget(M, triple);
  LLVMTargetDataRef dl = LLVMCreateTargetDataLayout(T);
  LLVMSetModuleDataLayout(M, dl);
  LLVMDisposeTargetData(dl);

  B = LLVMCreateBuilderInContext(C);

  codegen_global_declare(tu->globals);

  if (codegen_global_init(tu->globals))
    run_always_inline_pass(T);
  if (!opt_skip_verify) {
    if (LLVMVerifyModule(M, LLVMPrintMessageAction, NULL)) {
      error("Failed to verify module %s", module_id);
    }
  }
  if (gen_asm) {
    LLVMMemoryBufferRef asm_output_buffer = NULL;
    if (LLVMTargetMachineEmitToMemoryBuffer(T, M, LLVMAssemblyFile, &err,
                                            &asm_output_buffer)) {

      error("LLVM backend failed to emit memory buffer: %s", err);
    }
    const char *asm_data = LLVMGetBufferStart(asm_output_buffer);
    size_t asm_size = LLVMGetBufferSize(asm_output_buffer);
    fwrite(asm_data, sizeof(char), asm_size, out);
    fflush(out);
    LLVMDisposeMemoryBuffer(asm_output_buffer);
  } else {
    // print IR to out
    char *ir = LLVMPrintModuleToString(M);
    fputs(ir, out);
    fflush(out);
    LLVMDisposeMessage(ir);
  }

  // cleanup
  LLVMDisposeTargetMachine(T);
  LLVMDisposeMessage(triple);
  LLVMDisposeBuilder(B);
  LLVMDisposeModule(M);
  LLVMContextDispose(C);
}
