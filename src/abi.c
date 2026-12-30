#include "dcc.h"
#include <stdbool.h>

// AMD64 System V ABI classification for the x86-64 target.
// Ref: AMD64 psABI 3.2.3 (classification and register assignment).
// Ref: Clang 19.1.7, X86_64ABIInfo::classify, merge, postMerge and
// classifyArgumentType in clang/lib/CodeGen/Targets/X86.cpp.
// https://github.com/llvm/llvm-project/blob/llvmorg-19.1.7/clang/lib/CodeGen/Targets/X86.cpp
//
// One recursive walk with absolute byte offsets accumulates directly into the
// outer two eightbyte slots; failure means MEMORY.

static ABIClass merge_class(ABIClass accum, ABIClass field) {
  // AMD64-ABI 3.2.3p2 rule 4:
  // (a) equal classes stay equal, (b) NO_CLASS is neutral,
  // (c) MEMORY wins, (d) INTEGER wins, (e) x87 classes force MEMORY,
  // (f) otherwise the result is SSE.
  if (accum == field || field == ABI_NO_CLASS)
    return accum;
  if (field == ABI_MEMORY || accum == ABI_MEMORY)
    return ABI_MEMORY;
  if (accum == ABI_NO_CLASS)
    return field;
  if (accum == ABI_INTEGER || field == ABI_INTEGER)
    return ABI_INTEGER;
  if (field == ABI_X87 || field == ABI_X87UP || field == ABI_COMPLEX_X87 ||
      accum == ABI_X87 || accum == ABI_X87UP || accum == ABI_COMPLEX_X87)
    return ABI_MEMORY;
  return ABI_SSE;
}

static bool add_class(ABIClassification *result, int offset, ABIClass cls) {
  if (cls == ABI_NO_CLASS)
    return true;
  if (offset < 0 || offset >= 16)
    return false;
  ABIClass *slot = offset < 8 ? &result->lo : &result->hi;
  *slot = merge_class(*slot, cls);
  return *slot != ABI_MEMORY;
}

static bool classify(Type *ty, int offset, ABIClassification *result) {
  ty = unwrap_atomic(ty);
  if (!ty || ty->kind == TY_VOID)
    return true;

  if (is_integer(ty) || ty->kind == TY_PTR)
    return add_class(result, offset, ABI_INTEGER);

  if (ty->kind == TY_FLOAT || ty->kind == TY_DOUBLE)
    return add_class(result, offset, ABI_SSE);

  if (ty->kind == TY_LDOUBLE) {
    // x87 80-bit long double: X87/X87UP, passed in memory (no arg registers).
    // Ref: Clang 19.1.7 X86_64ABIInfo::classify, LongDouble case.
    if (offset != 0)
      return false;
    result->lo = merge_class(result->lo, ABI_X87);
    result->hi = merge_class(result->hi, ABI_X87UP);
    return result->lo != ABI_MEMORY && result->hi != ABI_MEMORY;
  }

  if (ty->kind == TY_ARRAY) {
    int size = type_size(ty);
    if (size < 0 || size > 16)
      return false;
    if (size == 0)
      return true;

    int len = ty->array.len;
    int elem_size = type_size(ty->array.elem);
    if (len <= 0 || elem_size <= 0)
      return false;
    int align = type_align(ty->array.elem);
    // AMD64-ABI 3.2.3p2 rule 1: arrays use the element type alignment.
    if (align <= 0 || offset % align)
      return false;

    for (int i = 0; i < len; i++)
      if (!classify(ty->array.elem, offset + i * elem_size, result))
        return false;
    return true;
  }

  if (ty->kind == TY_STRUCT || ty->kind == TY_UNION) {
    if (!ty->record)
      return false;
    int size = type_size(ty);
    // AMD64-ABI 3.2.3p2 rule 1: larger than two eightbytes is MEMORY.
    if (size < 0 || size > 16)
      return false;
    if (size == 0)
      return true;

    for (Member *m = ty->record->members; m; m = m->next) {
      if (m->is_bitfield) {
        // Unnamed and zero-width bit-fields are padding.
        // Ref: Clang 19.1.7 X86_64ABIInfo::classify (isUnnamedBitField).
        if (!m->name || m->bit_width <= 0)
          continue;
        // Bit-fields use their actual bits and may straddle an eightbyte.
        // Ref: Clang 19.1.7 X86_64ABIInfo::classify (BitField case).
        int start_bit = (offset + m->offset) * 8 + m->bit_offset;
        int end_bit = start_bit + m->bit_width;
        if (start_bit < 0 || end_bit > 128)
          return false;
        if (start_bit < 64 && !add_class(result, 0, ABI_INTEGER))
          return false;
        if (end_bit > 64 && !add_class(result, 8, ABI_INTEGER))
          return false;
        continue;
      }

      int msize = type_size(m->ty);
      if (msize == 0)
        continue;
      if (msize < 0)
        return false;
      int member_offset = offset + m->offset;
      int align = type_align(m->ty);
      // AMD64-ABI 3.2.3p2 rule 1: unaligned non-bit-field member => MEMORY.
      // Ref: Clang 19.1.7 X86_64ABIInfo::classify (IsInMemory).
      if (align <= 0 || member_offset % align)
        return false;
      if (!classify(m->ty, member_offset, result))
        return false;
    }
    return true;
  }

  return false;
}

ABIClassification classify_sysv(Type *ty) {
  ABIClassification result = {ABI_NO_CLASS, ABI_NO_CLASS};
  if (!classify(ty, 0, &result) || result.lo == ABI_MEMORY ||
      result.hi == ABI_MEMORY)
    return (ABIClassification){ABI_MEMORY, ABI_MEMORY};

  // AMD64-ABI 3.2.3p2 rule 5 post-merge cleanup.
  // Ref: Clang 19.1.7, X86_64ABIInfo::postMerge.
  if (result.hi == ABI_X87UP && result.lo != ABI_X87)
    return (ABIClassification){ABI_MEMORY, ABI_MEMORY};
  if (result.hi == ABI_SSEUP && result.lo != ABI_SSE)
    result.hi = ABI_SSE;
  return result;
}

ABIRegCounts abi_register_counts(ABIClassification cls) {
  ABIClass classes[2] = {cls.lo, cls.hi};
  int gp = 0, sse = 0;
  for (int i = 0; i < 2; i++) {
    if (classes[i] == ABI_INTEGER)
      gp++;
    else if (classes[i] == ABI_SSE)
      sse++;
    else if (classes[i] != ABI_NO_CLASS && classes[i] != ABI_SSEUP)
      // AMD64-ABI 3.2.3p3 rule 5: x87 and MEMORY use no argument registers.
      return (ABIRegCounts){0, 0};
  }
  return (ABIRegCounts){.gp = gp, .sse = sse};
}
