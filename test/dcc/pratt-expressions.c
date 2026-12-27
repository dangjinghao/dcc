#include "test.h"

static int calls;

static int counted(int value) {
  calls++;
  return value;
}

static int pair(int x, int y) { return x * 10 + y; }

int main() {
  // Assignment chains are right-associative.
  int a, b, c;
  ASSERT(5, a = b = c = 5);
  ASSERT(5, a);
  ASSERT(5, b);
  ASSERT(5, c);

  // Mixed compound assignments associate right.
  int x = 1, y = 2, z = 3;
  ASSERT(7, x += y *= z);
  ASSERT(7, x);
  ASSERT(6, y);
  ASSERT(3, z);

  // All assignment operators.
  int t = 4;
  t += 6;
  ASSERT(10, t);
  t -= 3;
  ASSERT(7, t);
  t *= 5;
  ASSERT(35, t);
  t /= 7;
  ASSERT(5, t);
  t %= 3;
  ASSERT(2, t);
  t <<= 4;
  ASSERT(32, t);
  t >>= 2;
  ASSERT(8, t);
  t &= 12;
  ASSERT(8, t);
  t |= 3;
  ASSERT(11, t);
  t ^= 5;
  ASSERT(14, t);

  // Conditional chains associate right; the middle accepts commas.
  ASSERT(2, 0 ? 1 : 1 ? 2 : 3);
  ASSERT(3, 0 ? 1 : 0 ? 2 : 3);
  ASSERT(2, 1 ? 0 ? 1 : 2 : 3);
  int mid = 0;
  ASSERT(3, (1 ? mid = 1, mid + 2 : 0));
  ASSERT(1, mid);
  mid = 0;
  ASSERT(5, (0 ? mid = 1, mid + 2 : 5));
  ASSERT(0, mid);
  int sel = 0;
  ASSERT(7, sel = 0 ? 1 : 7);
  ASSERT(7, sel);

  // Commas separate call arguments; parentheses form comma expressions.
  ASSERT(12, pair(1, 2));
  ASSERT(32, pair((1, 3), 2));
  ASSERT(21, pair((1, 2), (0, 1)));
  int arg_a = 0, arg_b = 0;
  ASSERT(34, pair(arg_a = 3, arg_b = 4));
  ASSERT(3, arg_a);
  ASSERT(4, arg_b);
  int arg_seq = 0;
  ASSERT(32, pair((arg_seq = 1, arg_seq + 2), 2));
  ASSERT(1, arg_seq);

  // Comma evaluates left-to-right and yields its right operand.
  int seq = 0;
  int out = (seq = seq * 10 + 1, seq = seq * 10 + 2, seq = seq * 10 + 3, seq);
  ASSERT(123, out);
  ASSERT(123, seq);

  // Conditional and GNU `?:` evaluate only the selected side once.
  calls = 0;
  ASSERT(3, 1 ? counted(3) : counted(4));
  ASSERT(1, calls);
  calls = 0;
  ASSERT(4, 0 ? counted(3) : counted(4));
  ASSERT(1, calls);
  calls = 0;
  ASSERT(7, counted(7) ?: counted(99));
  ASSERT(1, calls);
  calls = 0;
  ASSERT(9, counted(0) ?: counted(9));
  ASSERT(2, calls);
  int once = 5;
  ASSERT(5, once++ ?: 99);
  ASSERT(6, once);

  // Logical operators short-circuit.
  calls = 0;
  ASSERT(0, 0 && counted(1));
  ASSERT(0, calls);
  ASSERT(1, 1 || counted(1));
  ASSERT(0, calls);

  printf("OK\n");
  return 0;
}
