#include "test.h"

#define EQ(a, b) ASSERT(1, __builtin_types_compatible_p(a, b))
#define TYPEOF_IS(e, t) EQ(typeof(e), t)

enum NonNeg { NN0 = 0, NN1 = 1, NN2 = 2, NN3 = 3 };
enum Mixed { MIX_NEG = -1, MIX_ZERO = 0, MIX_POS = 1 };
struct EnumBF {
  enum NonNeg narrow : 2;
  enum NonNeg full : 32;
  enum Mixed signed_bf : 2;
  unsigned int u_narrow : 2;
  unsigned int u_full : 32;
  int s_narrow : 2;
};

int main() {
  TYPEOF_IS(MIX_POS, int);
  struct EnumBF x = {};
  x.narrow = NN2;
  ASSERT(2, (int)x.narrow);
  x.narrow = NN3;
  ASSERT(3, (int)x.narrow);
  TYPEOF_IS(x.narrow + 0, int);
  x.signed_bf = MIX_NEG;
  ASSERT(-1, (int)x.signed_bf);
  x.signed_bf = MIX_POS;
  ASSERT(1, (int)x.signed_bf);
  TYPEOF_IS(x.signed_bf + 0, int);
  enum NonNeg e = NN3;
  TYPEOF_IS(e + 0, unsigned int);
  ASSERT(0, (e - 4) < 0);
  ASSERT(1, (long)(enum NonNeg)-1 == 4294967295L);
  enum Mixed m = MIX_NEG;
  TYPEOF_IS(m + 0, int);
  x.full = NN3;
  ASSERT(3, (int)x.full);
  TYPEOF_IS(x.full + 0, unsigned int);
  x.u_narrow = 3;
  ASSERT(3, (int)x.u_narrow);
  TYPEOF_IS(x.u_narrow + 0, int);
  x.u_full = 0xffffffffU;
  ASSERT(1, x.u_full == 0xffffffffU);
  TYPEOF_IS(x.u_full + 0, unsigned int);
  x.s_narrow = -2;
  ASSERT(-2, (int)x.s_narrow);
  TYPEOF_IS(x.s_narrow + 0, int);
  printf("OK\n");
  return 0;
}
