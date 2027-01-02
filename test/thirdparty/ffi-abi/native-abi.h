#ifndef NATIVE_ABI_H
#define NATIVE_ABI_H

#include "abi.h"

// Integer and floating members overlap in one INTEGER-class union.
union NativeIntDouble {
  int i;
  double d;
};

// Floating-only members keep the union in the SSE class.
union NativeFloats {
  float f;
  double d;
};

// Bitfields plus double: INTEGER low eightbyte, SSE high eightbyte.
struct NativeBitDouble {
  signed int s : 5;
  unsigned int u : 7;
  double d;
};

union NativeIntDouble native_union_roundtrip(union NativeIntDouble value,
                                              int delta);
int native_union_int(union NativeIntDouble value);
double native_union_double(union NativeIntDouble value);
union NativeIntDouble native_union_make_double(double value);

union NativeFloats native_floats_bump(union NativeFloats value, float delta);
float native_floats_float(union NativeFloats value);
double native_floats_double(union NativeFloats value);
union NativeFloats native_floats_make_double(double value);

struct NativeBitDouble native_bitdouble_bump(struct NativeBitDouble value,
                                             int delta);
long native_bitdouble_sum(struct NativeBitDouble value);

// Eight doubles exhaust SSE registers, forcing the following mixed struct to
// the stack without consuming a GP register; tail still uses GP.
long native_fp_spill(double a, double b, double c, double d, double e,
                     double f, double g, double h, struct Mixed value,
                     long tail);

double native_va_mixed(int tag, ...);
double native_va_gp_spill(int tag, ...);
double native_va_fp_spill(int tag, ...);

#endif
