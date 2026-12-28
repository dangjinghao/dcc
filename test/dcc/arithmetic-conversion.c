#include "test.h"

#define EQ(a, b) ASSERT(1, __builtin_types_compatible_p(a, b))
#define TYPEOF_IS(expr, type) EQ(typeof(expr), type)

struct Bits {
  unsigned int narrow : 3;
  unsigned int wide : 32;
};

int main() {
  // Integer promotions.
  TYPEOF_IS((unsigned char)1 + 0, int);
  TYPEOF_IS((unsigned short)1 + 0, int);
  TYPEOF_IS(1U + 0, unsigned int);
  TYPEOF_IS(1UL + 0, unsigned long);

  // LP64 usual arithmetic conversions, including same-width mixed ranks.
  TYPEOF_IS(1 + 1U, unsigned int);
  TYPEOF_IS(1L + 1U, long);
  TYPEOF_IS(1LL + 1U, long long);
  TYPEOF_IS(1L + 1UL, unsigned long);
  TYPEOF_IS(1LL + 1UL, unsigned long long);
  TYPEOF_IS(1UL + 1LL, unsigned long long);
  TYPEOF_IS(1ULL + 1L, unsigned long long);
  ASSERT(1, (-2L + 1U) < 0);
  ASSERT(1, (-2LL + 1UL) == -1ULL);
  ASSERT(1, (-2LL + 1UL) > 0);

  // Floating usual arithmetic conversions.
  TYPEOF_IS(1 + 1.0f, float);
  TYPEOF_IS(1.0f + 1.0, double);
  TYPEOF_IS(1.0 + 1.0L, long double);
  TYPEOF_IS(1ULL + 1.0f, float);
  TYPEOF_IS(1ULL + 1.0, double);
  ASSERT(1, 1 + 1.5f == 2.5f);
  ASSERT(1, 1.5f + 2.25 == 3.75);
  ASSERT(1, 2.25 + 1.5L == 3.75L);

  // Narrow unsigned bitfields promote to int; 32-bit ones stay unsigned int.
  struct Bits bits = {0};
  bits.narrow = 7;
  bits.wide = 0xffffffffu;
  TYPEOF_IS(+bits.narrow, int);
  TYPEOF_IS(bits.narrow + 0, int);
  TYPEOF_IS(+bits.wide, unsigned int);
  TYPEOF_IS(bits.wide + 0, unsigned int);
  ASSERT(1, -bits.narrow < 0);
  ASSERT(1, bits.narrow - 8 < 0);
  ASSERT(1, bits.wide > 0);
  ASSERT(1, bits.wide == 0xffffffffu);

  // Shifts promote both operands independently; the left type is the result.
  TYPEOF_IS((unsigned short)1 << 1UL, int);
  TYPEOF_IS((unsigned short)1 >> 1UL, int);
  TYPEOF_IS(1 << 1U, int);
  TYPEOF_IS(1 >> 1U, int);
  TYPEOF_IS(1U << 1L, unsigned int);
  TYPEOF_IS(1U >> 1L, unsigned int);
  TYPEOF_IS((char)1 << 1ULL, int);
  unsigned short us = 0x8000;
  ASSERT(65536, us << 1UL);
  ASSERT(16384, us >> 1UL);
  ASSERT(-2, -4 >> 1UL);
  ASSERT(1, (-4 >> 1UL) < 0);
  unsigned int ui = 0x80000000u;
  ASSERT(1, (ui >> 31UL) == 1U);

  printf("OK\n");
  return 0;
}
