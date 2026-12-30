#include "test.h"

enum { E_EXPECT = __builtin_expect(3, 0) };
int g_expect = __builtin_expect(5, 1);
char g_expect_array[__builtin_expect(2, 0)];

int main() {
  int n = 0;
  int hint = 0;
  ASSERT(1, _Generic(__builtin_expect(1, 0), long: 1, default: 0));
  ASSERT(42, __builtin_expect(42, 0));
  ASSERT(-1, __builtin_expect(-1, 1));
  ASSERT(3, E_EXPECT);
  ASSERT(5, g_expect);
  ASSERT(2, sizeof(g_expect_array));
  ASSERT(7, __builtin_expect(n += 7, 0));
  ASSERT(7, n);
  ASSERT(0, __builtin_expect(0, ++hint));
  ASSERT(0, hint);
  ASSERT(1, __builtin_expect(!!(1 == 1), 0));
  ASSERT(0, __builtin_expect(!!(1 == 0), 0));

  n = 0;
  hint = 10;
  ASSERT(1, __builtin_expect(++n, ++hint));
  ASSERT(1, n);
  ASSERT(11, hint);

  hint = 0;
  ASSERT(0, __builtin_expect(0 && n, ++hint));
  ASSERT(0, hint);

  hint = 0;
  ASSERT(4, __builtin_expect(1.5 + 2.5, ++hint));
  ASSERT(0, hint);

  printf("OK\n");
  return 0;
}
