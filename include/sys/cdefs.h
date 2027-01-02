#ifndef DCC_SYS_CDEFS_H
#define DCC_SYS_CDEFS_H

#if defined(__DCC__)
// glibc defines away __attribute__ when __GNUC__ is not defined;
// push/pop preserves any user definition while removing glibc's fallback.
#pragma push_macro("__attribute__")
#include_next <sys/cdefs.h>
#pragma pop_macro("__attribute__")
#else
#include_next <sys/cdefs.h>
#endif

#endif
