#include "test.h"

#define EQ(a, b) ASSERT(1, __builtin_types_compatible_p(a, b))
#define TYPEOF_IS(e, t) EQ(typeof(e), t)

struct Bits {
  signed long s24 : 24;
  unsigned long u3 : 3;
  signed long s32 : 32;
  unsigned long u32 : 32;
  signed long s40 : 40;
  signed long long sll32 : 32;
  unsigned long long ull32 : 32;
  unsigned long long ull40 : 40;
};

int main(void) {
  struct Bits b = {};
  b.s24 = -65794;
  TYPEOF_IS(b.s24 + 0, int);
  ASSERT(1, b.s24 == 0xFFFEFEFEU);

  b.u3 = 1;
  TYPEOF_IS(b.u3 - 2, int);
  ASSERT(1, (b.u3 - 2) < 0);

  TYPEOF_IS(b.s32 + 0, int);
  TYPEOF_IS(b.u32 + 0, unsigned int);
  TYPEOF_IS(b.sll32 + 0, int);
  TYPEOF_IS(b.ull32 + 0, unsigned int);
  b.ull32 = 0xFFFFFFFFU;
  ASSERT(0, b.ull32 + 1);

  ASSERT(4, sizeof(+b.s24));
  ASSERT(4, sizeof(+b.sll32));
  ASSERT(8, sizeof(+b.s40));
  ASSERT(8, sizeof(+b.ull40));

  TYPEOF_IS((long)b.u3, long);
  TYPEOF_IS(+(unsigned int)b.u3, unsigned int);
  TYPEOF_IS((long long)b.s24, long long);

  printf("OK\n");
  return 0;
}
