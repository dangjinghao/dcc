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

#define va_arg(ap, ty) __builtin_va_arg(ap, ty)

#endif

typedef __va_list_tag va_list[1];

#define va_start(ap, param) __builtin_va_start(ap, param)
#define va_end(ap) __builtin_va_end(ap)
#define va_copy(dest, src) __builtin_va_copy(dest, src)

#define __GNUC_VA_LIST 1
typedef va_list __gnuc_va_list;
#endif
