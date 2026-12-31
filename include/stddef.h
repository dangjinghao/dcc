#ifndef __STDDEF_H
#define __STDDEF_H

#define NULL ((void *)0)

typedef unsigned long size_t;
typedef long ptrdiff_t;
typedef unsigned int wchar_t;
// Match x86-64 GCC/Clang: struct alignment is that of long double.
typedef struct {
  long long __max_align_ll;
  long double __max_align_ld;
} max_align_t;

#define offsetof(type, member) ((size_t)&(((type *)0)->member))

#endif
