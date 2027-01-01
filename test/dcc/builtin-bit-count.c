#include "test.h"

#define IS_INT(x) _Generic((x), int: 1, default: 0)

enum {
  E_CLZ = __builtin_clz(1),
  E_CTZ = __builtin_ctz(8),
  E_CLZL = __builtin_clzl(1),
  E_CTZL = __builtin_ctzl(1UL << 40),
  E_CLZLL = __builtin_clzll(1),
  E_CTZLL = __builtin_ctzll(1ULL << 63),
  E_SHORT = 0 ? __builtin_clz(0) : 7,
};

int g_clz = __builtin_clz(256), g_ctz = __builtin_ctz(256);
int g_clzl = __builtin_clzl(1), g_ctzl = __builtin_ctzl(1UL << 40);
int g_clzll = __builtin_clzll(1), g_ctzll = __builtin_ctzll(1ULL << 63);
int g_short = 0 && __builtin_clz(0);

static int clz_dyn(unsigned int x) { return __builtin_clz(x); }
static int ctz_dyn(unsigned int x) { return __builtin_ctz(x); }
static int clzl_dyn(unsigned long x) { return __builtin_clzl(x); }
static int ctzl_dyn(unsigned long x) { return __builtin_ctzl(x); }
static int clzll_dyn(unsigned long long x) { return __builtin_clzll(x); }
static int ctzll_dyn(unsigned long long x) { return __builtin_ctzll(x); }

int main(void) {
  ASSERT(31, __builtin_clz(1));
  ASSERT(2, __builtin_ctz(4));
  ASSERT(63, __builtin_clzl(1));
  ASSERT(40, __builtin_ctzl(1UL << 40));
  ASSERT(63, __builtin_clzll(1));
  ASSERT(63, __builtin_ctzll(1ULL << 63));
  ASSERT(31, E_CLZ);
  ASSERT(3, E_CTZ);
  ASSERT(63, E_CLZL);
  ASSERT(40, E_CTZL);
  ASSERT(63, E_CLZLL);
  ASSERT(63, E_CTZLL);
  ASSERT(7, E_SHORT);
  ASSERT(23, g_clz);
  ASSERT(8, g_ctz);
  ASSERT(63, g_clzl);
  ASSERT(40, g_ctzl);
  ASSERT(63, g_clzll);
  ASSERT(63, g_ctzll);
  ASSERT(0, g_short);
  ASSERT(1, IS_INT(__builtin_clz(1)) & IS_INT(__builtin_ctz(1)) &
                IS_INT(__builtin_clzl(1)) & IS_INT(__builtin_ctzl(1)) &
                IS_INT(__builtin_clzll(1)) & IS_INT(__builtin_ctzll(1)));
  ASSERT(0, __builtin_clz(-1));
  ASSERT(2, __builtin_ctz(-4));
  ASSERT(0, __builtin_clzl(-1L));
  ASSERT(0, __builtin_clzll(-1LL));
  // Wider arguments narrow to the builtin's converted unsigned type.
  ASSERT(31, __builtin_clz(0x100000001ULL));
  ASSERT(3, __builtin_ctz(0x100000008ULL));
  ASSERT(23, clz_dyn(256));
  ASSERT(8, ctz_dyn(256));
  ASSERT(55, clzl_dyn(256UL));
  ASSERT(8, ctzl_dyn(256UL));
  ASSERT(55, clzll_dyn(256ULL));
  ASSERT(8, ctzll_dyn(256ULL));
  int side = 0;
  ASSERT(31, __builtin_clz(++side));
  ASSERT(1, side);
  side = 3;
  ASSERT(2, __builtin_ctzl(side <<= 2));
  ASSERT(12, side);
  unsigned long long wide = 1;
  ASSERT(63, __builtin_clzll(wide++));
  ASSERT(2, wide);
  int flag = 0;
  side = 0;
  ASSERT(0, flag && __builtin_clz(++side));
  ASSERT(0, side);
  flag = 1;
  ASSERT(1, flag || __builtin_ctz(++side));
  ASSERT(0, side);
  flag = 0;
  ASSERT(0, flag && __builtin_clz(0));
  flag = 1;
  ASSERT(1, flag || __builtin_ctzll(0));
  printf("OK\n");
  return 0;
}
