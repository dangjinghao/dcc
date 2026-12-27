#include "test.h"

int main() {
  // Precedence across levels.
  ASSERT(7, 1 + 2 * 3);
  ASSERT(8, 1 << 2 + 1);
  ASSERT(3, 1 | 2 ^ 3 & 1);
  ASSERT(1, 1 == 2 < 3);
  ASSERT(1, 0 || 1 && 1);
  ASSERT(1, 3 > 2 + 0);

  // Left associativity at the same level.
  ASSERT(5, 10 - 3 - 2);
  ASSERT(2, 8 >> 1 >> 1);
  ASSERT(1, 1 == 2 == 0);

  // Pointer arithmetic.
  int arr[4] = {10, 20, 30, 40};
  int *p = arr + 1;
  ASSERT(20, *p);
  ASSERT(40, *(p + 2));
  ASSERT(10, *(p - 1));
  ASSERT(2, p + 2 - p);

  // Short-circuit evaluation.
  int side = 0;
  ASSERT(0, 0 && (side = 1));
  ASSERT(0, side);
  ASSERT(1, 1 || (side = 1));
  ASSERT(0, side);

  // Boundaries with assignment, comma, conditional and unary/cast.
  int a = 0;
  ASSERT(3, a = 1 + 2);
  ASSERT(5, (a = 3, a + 2));
  ASSERT(8, 0 ? 0 : 2 * 4);
  ASSERT(-3, -1 * 3);
  ASSERT(3, (int)2.9 + 1);

  printf("OK\n");
  return 0;
}
