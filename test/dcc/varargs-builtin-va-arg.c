#include "test.h"
#include <stdarg.h>

struct __attribute__((aligned(16))) Pad {
  int x;
};

static int ap_evals;

static va_list *identity(va_list *ap) {
  ap_evals++;
  return ap;
}

static void check_pad(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  struct Pad p = va_arg(ap, struct Pad);
  int next = va_arg(ap, int);
  int last = va_arg(ap, int);
  ASSERT(0, (int)((long)&p & 15));
  ASSERT(1234, p.x);
  ASSERT(56, next);
  ASSERT(78, last);
  va_end(ap);
}

static int take_va_list(va_list ap) {
  int a = va_arg(ap, int);
  int b = va_arg(ap, int);
  return a * 100 + b;
}

static void check_param(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  int result = take_va_list(ap);
  va_end(ap);
  ASSERT(1203, result);
}

static void check_once(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  int v = va_arg(*identity(&ap), int);
  int w = va_arg(ap, int);
  ASSERT(1, ap_evals);
  ASSERT(91, v);
  ASSERT(92, w);
  va_end(ap);
}

static void check_pad_member(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  ASSERT(1234, va_arg(ap, struct Pad).x);
  va_end(ap);
}

static void check_long_double(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  long double v = va_arg(ap, long double);
  int tail = va_arg(ap, int);
  ASSERT(1, v == 3.25L);
  ASSERT(44, tail);
  va_end(ap);
}

static void check_pad_tail(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  ASSERT(1, va_arg(ap, int));
  ASSERT(2, va_arg(ap, int));
  ASSERT(3, va_arg(ap, int));
  ASSERT(4, va_arg(ap, int));
  struct Pad p1 = va_arg(ap, struct Pad);
  ASSERT(1234, p1.x);
  ASSERT(8, va_arg(ap, int));
  struct Pad p2 = va_arg(ap, struct Pad);
  ASSERT(1234, p2.x);
  ASSERT(9, va_arg(ap, int));
  va_end(ap);
}

int main(void) {
  struct Pad p = {1234};
  check_pad(0, p, 56, 78);
  check_pad_tail(0, 1, 2, 3, 4, p, 8, p, 9);
  check_pad_member(0, p);
  check_param(1203, 12, 3);
  check_once(0, 91, 92);
  check_long_double(0, 3.25L, 44);
  printf("OK\n");
  return 0;
}
