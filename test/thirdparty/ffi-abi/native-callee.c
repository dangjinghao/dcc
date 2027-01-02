#include <stdarg.h>
#include "native-abi.h"

union NativeIntDouble native_union_roundtrip(union NativeIntDouble value,
                                              int delta) {
  value.i += delta;
  return value;
}

int native_union_int(union NativeIntDouble value) { return value.i; }

double native_union_double(union NativeIntDouble value) { return value.d; }

union NativeIntDouble native_union_make_double(double value) {
  union NativeIntDouble result = {0};
  result.d = value;
  return result;
}

union NativeFloats native_floats_bump(union NativeFloats value, float delta) {
  value.f += delta;
  return value;
}

float native_floats_float(union NativeFloats value) { return value.f; }

double native_floats_double(union NativeFloats value) { return value.d; }

union NativeFloats native_floats_make_double(double value) {
  union NativeFloats result = {0};
  result.d = value;
  return result;
}

struct NativeBitDouble native_bitdouble_bump(struct NativeBitDouble value,
                                             int delta) {
  struct NativeBitDouble result = {0};
  result.s = value.s + delta;
  result.u = value.u + (unsigned int)delta;
  result.d = value.d + (double)delta * 0.25;
  return result;
}

long native_bitdouble_sum(struct NativeBitDouble value) {
  return (long)value.s * 1000 + (long)value.u * 10 +
         (long)(value.d * 4.0);
}

long native_fp_spill(double a, double b, double c, double d, double e,
                     double f, double g, double h, struct Mixed value,
                     long tail) {
  return (long)(a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h) +
         (long)value.i * 9 + (long)(value.d * 8) + 11 * tail;
}

double native_va_mixed(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  union NativeIntDouble id = va_arg(ap, union NativeIntDouble);
  union NativeFloats ff = va_arg(ap, union NativeFloats);
  struct NativeBitDouble bd = va_arg(ap, struct NativeBitDouble);
  struct Mixed mix = va_arg(ap, struct Mixed);
  int tail_i = va_arg(ap, int);
  double tail_d = va_arg(ap, double);
  va_end(ap);
  return (double)tag * 1000000.0 + id.d * 10000.0 + ff.d * 1000.0 +
         (double)bd.s * 100.0 + (double)bd.u * 10.0 + bd.d * 5.0 +
         (double)mix.i * 2.5 + mix.d + (double)tail_i * 0.25 +
         tail_d * 0.125;
}

double native_va_gp_spill(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  double total = 0.0;
  for (int i = 1; i <= 5; i++)
    total += (double)i * va_arg(ap, int);
  struct NativeBitDouble bd = va_arg(ap, struct NativeBitDouble);
  double tail = va_arg(ap, double);
  va_end(ap);
  return (double)tag * 100000.0 + total * 100.0 +
         (double)bd.s * 10.0 + (double)bd.u + bd.d * 20.0 +
         tail * 40.0;
}

double native_va_fp_spill(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  double total = 0.0;
  for (int i = 1; i <= 8; i++)
    total += (double)i * va_arg(ap, double);
  struct Mixed mix = va_arg(ap, struct Mixed);
  union NativeFloats ff = va_arg(ap, union NativeFloats);
  long tail = va_arg(ap, long);
  va_end(ap);
  return (double)tag * 100000.0 + total * 10.0 +
         (double)mix.i * 0.5 + mix.d * 0.25 + ff.d * 0.125 +
         (double)tail * 1000.0;
}
