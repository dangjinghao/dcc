#include "test.h"
#include <stdarg.h>

// C11 f(): declaration without a prototype.
int no_proto() { return 11; }

// C11 f(void): zero-parameter prototype. A prior f() declaration is compatible.
int zero_proto();
int zero_proto(void);
int zero_proto(void) { return 22; }

// Existing extension f(...): variadic prototype with no named parameters.
int ellipsis_only(...) { return 33; }

// No-prototype declaration merged with a later prototype definition.
int merged();
int merged(int left, int right) { return left - right; }

// Function pointer compatibility with one prototype and one no-prototype side.
int proto_int_double(int, double);
int proto_float(float);

// No-prototype call followed by a later prototype definition.
int promoted();
int call_promoted(void) { return promoted((char)3, 2.5f); }
int promoted(int x, double d) { return x * 100 + (int)(d * 10); }

// Fixed prototype plus variadic arguments exercises default promotions.
int fixed_var(int n, ...);
int fixed_var(int count, ...) {
  va_list ap;
  va_start(ap, count);
  int a = va_arg(ap, int);
  double b = va_arg(ap, double);
  int c = va_arg(ap, int);
  va_end(ap);
  return count * 1000 + a * 100 + (int)b * 10 + c;
}

// More than the initial parameter capacity; prototype names are unused.
int sum20(int, int, int, int, int, int, int, int, int, int, int, int, int, int,
          int, int, int, int, int, int);
int sum20(int p0, int p1, int p2, int p3, int p4, int p5, int p6, int p7,
          int p8, int p9, int p10, int p11, int p12, int p13, int p14, int p15,
          int p16, int p17, int p18, int p19) {
  return p0 + p1 + p2 + p3 + p4 + p5 + p6 + p7 + p8 + p9 + p10 + p11 + p12 +
         p13 + p14 + p15 + p16 + p17 + p18 + p19;
}

int main() {
  // Prototype compatibility rules.
  ASSERT(1, __builtin_types_compatible_p(typeof(no_proto), typeof(zero_proto)));
  ASSERT(0,
         __builtin_types_compatible_p(typeof(no_proto), typeof(ellipsis_only)));
  ASSERT(0, __builtin_types_compatible_p(typeof(no_proto), typeof(fixed_var)));
  ASSERT(0, __builtin_types_compatible_p(typeof(zero_proto),
                                         typeof(ellipsis_only)));
  ASSERT(0, __builtin_types_compatible_p(typeof(ellipsis_only),
                                         typeof(fixed_var)));
  ASSERT(1, __builtin_types_compatible_p(typeof(fixed_var), typeof(fixed_var)));
  ASSERT(1, __builtin_types_compatible_p(typeof(&no_proto),
                                         typeof(&proto_int_double)));
  ASSERT(0,
         __builtin_types_compatible_p(typeof(&no_proto), typeof(&proto_float)));

  ASSERT(11, no_proto());
  ASSERT(22, zero_proto());
  ASSERT(33, ellipsis_only());
  ASSERT(33, ellipsis_only((char)-1, 2.5f, 3L));
  ASSERT(5, merged(9, 4));
  ASSERT(325, call_promoted());
  ASSERT(1234, fixed_var(1, (char)2, 3.5f, 4));
  ASSERT(210, sum20(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17,
                    18, 19, 20));

  printf("OK\n");
  return 0;
}
