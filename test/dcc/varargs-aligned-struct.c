#include "test.h"
#include <stdarg.h>

struct A {
  long a;
  long b;
} __attribute__((aligned(16)));

static void check(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  struct A a = va_arg(ap, struct A);
  int tail = va_arg(ap, int);
  ASSERT(123, tag);
  ASSERT(111, (int)a.a);
  ASSERT(222, (int)a.b);
  ASSERT(333, tail);
  va_end(ap);
}

// Place one stack argument before the struct to require alignment padding.
static void check_stack(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  for (int i = 1; i <= 6; i++)
    ASSERT(i, va_arg(ap, int));
  struct A a = va_arg(ap, struct A);
  ASSERT(111, a.a);
  ASSERT(222, a.b);
  ASSERT(333, va_arg(ap, int));
  va_end(ap);
}

int main(void) {
  struct A a = {111, 222};
  check(123, a, 333);
  check_stack(0, 1, 2, 3, 4, 5, 6, a, 333);
  printf("OK\n");
  return 0;
}
