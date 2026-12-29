#include "test.h"

#define EQ(a, b) ASSERT(1, __builtin_types_compatible_p(a, b))
#define TYPEOF_IS(expr, type) EQ(typeof(expr), type)

struct Bits {
  unsigned int narrow : 3;
};

struct WideBits {
  unsigned long x : 64;
};

static int calls;

static int index_once(void) {
  calls++;
  return 1;
}

static int *ptr_once(int *p) {
  calls++;
  return p;
}

static double value_once(double v) {
  calls++;
  return v;
}

int main() {
  // int *= double converts the operation result back to int.
  int x = 3;
  TYPEOF_IS(x *= 1.5, int);
  ASSERT(4, x *= 1.5);
  ASSERT(4, x);

  // Narrow lhs divides by the wider rhs without truncating the rhs.
  unsigned char uc = 200;
  ASSERT(0, uc /= 300);
  ASSERT(0, uc);

  // Mixed signed/unsigned operation uses unsigned arithmetic.
  int neg = -3;
  ASSERT(2147483646, neg /= 2U);
  ASSERT(2147483646, neg);

  // Shift counts promote independently and keep wide left widths.
  unsigned char byte = 0x81;
  ASSERT(2, byte <<= 1);
  int s = -16;
  unsigned char count = 2;
  ASSERT(-4, s >>= count);
  unsigned long wide = 1;
  int wide_count = 40;
  ASSERT(1, (wide <<= wide_count) == (1UL << 40));
  ASSERT(1, (wide >>= wide_count) == 1UL);

  // _Bool converts arithmetic results to 0 or 1.
  _Bool b = 0;
  ASSERT(1, b += 2);
  ASSERT(1, b);
  ASSERT(0, b -= 1);
  ASSERT(0, b);
  _Bool fraction = 0;
  ASSERT(1, fraction += 0.5);
  ASSERT(1, fraction);
  _Bool half = 1;
  ASSERT(0, half /= 2);
  ASSERT(0, half);

  // Narrow unsigned bitfields promote for the operation and wrap on store.
  struct Bits bits = {0};
  bits.narrow = 5;
  ASSERT(7, bits.narrow *= 1.5);
  ASSERT(7, bits.narrow);
  bits.narrow = 5;
  ASSERT(7, bits.narrow += -6);
  ASSERT(7, bits.narrow);

  struct WideBits wide_bits = {0};
  wide_bits.x = 3;
  ASSERT(4, wide_bits.x *= 1.5);
  ASSERT(4, wide_bits.x);

  // volatile lhs still converts and stores normally.
  volatile int vi = 3;
  ASSERT(4, vi *= 1.5);
  ASSERT(4, vi);
  volatile unsigned char vc = 200;
  ASSERT(0, vc /= 300);

  // _Atomic int mixed with floating point keeps atomic load/store semantics.
  _Atomic int ai = 3;
  ASSERT(4, ai *= 1.5);
  ASSERT(4, ai);
  ASSERT(6, ai += 2.5);
  ASSERT(6, ai);
  ai = 5;
  ASSERT(2, ai /= 2.5);
  ASSERT(2, ai);

  volatile _Atomic int vai = 3;
  ASSERT(4, vai *= 1.5);
  ASSERT(4, vai);
  ASSERT(6, vai += 2);
  ASSERT(6, vai);

  // Pointer compound assignment promotes integer offsets.
  int arr[4] = {10, 20, 30, 40};
  int *p = arr;
  TYPEOF_IS(p += 1, int *);
  int *q = (p += 2);
  ASSERT(1, q == &arr[2]);
  ASSERT(30, *p);
  ASSERT(30, *q);
  ASSERT(1, (p -= 1) == &arr[1]);
  unsigned char step = 2;
  ASSERT(1, (p += step) == &arr[3]);
  ASSERT(40, *p);

  int *ap = arr;
  volatile _Atomic(int *) vap = ap;
  ASSERT(1, (vap += 1) == &arr[1]);
  ASSERT(1, vap == &arr[1]);

  // Subscript and function-call lhs/rhs side effects each happen once.
  int cells[3] = {2, 4, 6};
  calls = 0;
  ASSERT(6, cells[index_once()] *= value_once(1.5));
  ASSERT(6, cells[1]);
  ASSERT(2, calls);

  calls = 0;
  ASSERT(5, (*ptr_once(&cells[0])) += value_once(3.0));
  ASSERT(5, cells[0]);
  ASSERT(2, calls);

  calls = 0;
  int *cp = arr;
  ASSERT(1, (cp += index_once()) == &arr[1]);
  ASSERT(1, calls);

  printf("OK\n");
  return 0;
}
