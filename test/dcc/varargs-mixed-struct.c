#include "test.h"
#include <stdarg.h>

struct OneDouble {
  double d;
};

struct TwoDoubles {
  double a;
  double b;
};

struct FloatArray {
  float v[4];
};

struct MixedIS {
  char c;
  double d;
};

struct MixedSI {
  double d;
  char c;
};

static void check_regs(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  struct OneDouble od = va_arg(ap, struct OneDouble);
  struct TwoDoubles td = va_arg(ap, struct TwoDoubles);
  struct FloatArray fa = va_arg(ap, struct FloatArray);
  struct MixedIS mis = va_arg(ap, struct MixedIS);
  struct MixedSI msi = va_arg(ap, struct MixedSI);
  long tail = va_arg(ap, long);
  ASSERT(1, od.d == 1.5);
  ASSERT(1, td.a == 2.25);
  ASSERT(1, td.b == 3.75);
  ASSERT(1, fa.v[0] == 4.0f);
  ASSERT(1, fa.v[1] == 5.0f);
  ASSERT(1, fa.v[2] == 6.0f);
  ASSERT(1, fa.v[3] == 7.0f);
  ASSERT('A', mis.c);
  ASSERT(1, mis.d == 8.5);
  ASSERT(1, msi.d == 9.5);
  ASSERT('B', msi.c);
  ASSERT(10, tail);
  va_end(ap);
}

// GP registers are exhausted, so the mixed struct goes to memory without
// consuming an FP register; the following double still uses the FP bank.
static void check_gp_exhausted(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  for (int i = 1; i <= 5; i++)
    ASSERT(i, va_arg(ap, int));
  struct MixedIS mis = va_arg(ap, struct MixedIS);
  double d = va_arg(ap, double);
  ASSERT('C', mis.c);
  ASSERT(1, mis.d == 11.5);
  ASSERT(1, d == 12.5);
  va_end(ap);
}

// FP registers are exhausted, so the mixed struct goes to memory without
// consuming a GP register; the following int still uses the GP bank.
static void check_fp_exhausted(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  for (int i = 1; i <= 8; i++)
    ASSERT(1, va_arg(ap, double) == i);
  struct MixedSI msi = va_arg(ap, struct MixedSI);
  int tail = va_arg(ap, int);
  ASSERT(1, msi.d == 21.5);
  ASSERT('D', msi.c);
  ASSERT(42, tail);
  va_end(ap);
}

// Only one FP register remains, so an SSE/SSE struct must overflow whole and
// leave that register available for the following double.
static void check_sse_pair_one_left(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  for (int i = 1; i <= 7; i++)
    ASSERT(1, va_arg(ap, double) == i);
  struct TwoDoubles td = va_arg(ap, struct TwoDoubles);
  double tail = va_arg(ap, double);
  ASSERT(1, td.a == 31.5);
  ASSERT(1, td.b == 32.5);
  ASSERT(1, tail == 33.5);
  va_end(ap);
}

int main(void) {
  struct OneDouble od = {1.5};
  struct TwoDoubles td = {2.25, 3.75};
  struct FloatArray fa = {{4.0f, 5.0f, 6.0f, 7.0f}};
  struct MixedIS mis = {'A', 8.5};
  struct MixedSI msi = {9.5, 'B'};
  struct MixedIS stack_mis = {'C', 11.5};
  struct MixedSI stack_msi = {21.5, 'D'};
  struct TwoDoubles stack_td = {31.5, 32.5};

  check_regs(0, od, td, fa, mis, msi, 10L);
  check_gp_exhausted(0, 1, 2, 3, 4, 5, stack_mis, 12.5);
  check_fp_exhausted(0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0,
                     stack_msi, 42);
  check_sse_pair_one_left(0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, stack_td,
                          33.5);
  printf("OK\n");
  return 0;
}
