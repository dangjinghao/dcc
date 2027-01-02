#include "abi.h"
#include <stdarg.h>

struct Mixed mixed_roundtrip(struct Mixed value, long bias) {
  struct Mixed result;
  result.i = value.i + (int)bias;
  result.d = value.d + (double)bias * 0.5;
  return result;
}

// Six integer arguments exhaust GP registers, so the mixed struct spills to
// the stack while the following double still uses the FP registers.
long mixed_gp_spill(long a, long b, long c, long d, long e, long f,
                    struct Mixed value, double tail) {
  return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * value.i +
         (long)(8 * value.d) + (long)(4 * tail);
}

struct Large make_large(long base, double scale) {
  struct Large result;
  result.a = base;
  result.b = base + 1;
  result.c = base + (long)scale;
  result.d = base + (long)(scale * 2.0);
  return result;
}

double vararg_mix(int pairs, ...) {
  va_list ap;
  double total = 0.0;
  va_start(ap, pairs);
  for (int i = 0; i < pairs; i++) {
    int is_double = va_arg(ap, int);
    if (is_double)
      total += va_arg(ap, double);
    else
      total += (double)va_arg(ap, long);
  }
  va_end(ap);
  return total;
}

long call_closure(closure_fn callback, int tag, struct Mixed value,
                  double scale) {
  return callback(tag, value, scale);
}
