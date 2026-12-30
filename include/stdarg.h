#ifndef __STDARG_H
#define __STDARG_H

#if defined(__x86_64__) && !defined(_WIN64)
// Linux/macOS x86_64 SysV ABI
typedef struct {
  unsigned int gp_offset;
  unsigned int fp_offset;
  void *overflow_arg_area;
  void *reg_save_area;
} __va_list_tag;

static void *__va_arg_mem(__va_list_tag *ap, int sz, int align) {
  void *p = ap->overflow_arg_area;
  if (align > 8)
    p = (void *)(((unsigned long)p + align - 1) / align * align);
  ap->overflow_arg_area = (void *)(((unsigned long)p + sz + 7) / 8 * 8);
  return p;
}

// Ref: AMD64 psABI 3.5.7, va_arg steps 2-5.
// https://github.com/llvm/llvm-project/blob/llvmorg-19.1.7/clang/lib/CodeGen/Targets/X86.cpp#L2796-L2811
static void *__va_arg_gp(__va_list_tag *ap, int sz, int align, void *tmp) {
  int slots = (sz + 7) / 8;
  if (ap->gp_offset + slots * 8 > 48)
    return __va_arg_mem(ap, sz, align);

  void *r = ap->reg_save_area + ap->gp_offset;
  ap->gp_offset += slots * 8;
  // GP slots are only 8-byte aligned. Copy before a more strictly aligned load.
  // Ref: Clang 19.1.7, X86_64ABIInfo::EmitVAArg (X86.cpp:2872-2885).
  if (align > 8) {
    unsigned char *dst = (unsigned char *)tmp;
    unsigned char *src = (unsigned char *)r;
    for (int i = 0; i < sz; ++i)
      dst[i] = src[i];
    return tmp;
  }
  return r;
}

static void *__va_arg_fp(__va_list_tag *ap, int sz, int align) {
  if (ap->fp_offset >= 176)
    return __va_arg_mem(ap, sz, align);

  void *r = ap->reg_save_area + ap->fp_offset;
  ap->fp_offset += 16;
  return r;
}

// On x86-64 SysV, long double provides 16 bytes of 16-byte-aligned scratch
// space for a value occupying up to two GP slots.
#define va_arg(ap, ty)                                                         \
  ({                                                                           \
    int __va_klass = __builtin_reg_class(ty);                                  \
    long double __va_scratch;                                                  \
    void *__va_ptr =                                                           \
        __va_klass == 0                                                        \
            ? __va_arg_gp(ap, sizeof(ty), _Alignof(ty), &__va_scratch)         \
        : __va_klass == 1 ? __va_arg_fp(ap, sizeof(ty), _Alignof(ty))          \
                          : __va_arg_mem(ap, sizeof(ty), _Alignof(ty));        \
    *(ty *)__va_ptr;                                                           \
  })

#endif

typedef __va_list_tag va_list[1];

#define va_start(ap, param) __builtin_va_start(ap, param)
#define va_end(ap) __builtin_va_end(ap)
#define va_copy(dest, src) __builtin_va_copy(dest, src)

#define __GNUC_VA_LIST 1
typedef va_list __gnuc_va_list;
#endif
