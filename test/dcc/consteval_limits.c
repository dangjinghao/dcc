#include "test.h"

enum {
  E_INT_MAX = 2147483647,
  E_INT_MIN = -2147483647 - 1,
  E_ADD_EDGE = 2147483646 + 1,
  E_SUB_EDGE = -2147483647 - 1,
  E_MUL_EDGE = 1073741823 * 2,
  E_NEG_EDGE = -(-2147483647),
  E_DIV_EDGE = 2147483647 / -1,
  E_MOD_EDGE = -2147483647 % -1,
  E_SHIFT_EDGE = 1 << 30,
  E_RIGHT_NEG = -8 >> 2,
  E_SHORT_AND = 0 && (2147483647 + 1),
  E_SHORT_OR = 1 || (1 / 0),
  E_SHORT_COND = 1 ? 7 : (2147483647 + 1),
  E_SHORT_COND2 = 0 ? (1 / 0) : 9,
  E_UADD = 4294967295u + 1u == 0u,
  E_USUB = 0u - 1u == 4294967295u,
  E_UMUL = 4294967295u * 2u == 4294967294u,
  E_UNEG = -1u == 4294967295u,
  E_USHIFT = 0x80000000u >> 31,
  E_ULEFT = (1u << 31) == 0x80000000u,
  E_UCAST = (unsigned char)300 == 44,
  E_UCAST2 = (unsigned short)-1 == 65535u,
  E_UCAST3 = (unsigned int)-1 == 4294967295u,
};

int g_add_ok = 2147483646 + 1;
int g_sub_ok = -2147483647 - 1;
int g_mul_ok = 1073741823 * 2;
int g_neg_ok = -(-2147483647);
int g_div_ok = 2147483647 / -1;
int g_mod_ok = -2147483647 % -1;
long g_long_max = 9223372036854775807LL;
long g_long_min = -9223372036854775807LL - 1;
long g_long_add = 9223372036854775806LL + 1;
long g_long_mul = 4611686018427387903LL * 2;
long g_long_neg = -(-9223372036854775807LL);
unsigned int g_uadd = 4294967295u + 1u;
unsigned int g_usub = 0u - 1u;
unsigned int g_uneg = -1u;
unsigned long g_ulong_sub = 0UL - 1UL;
int g_short_and = 0 && (2147483647 + 1);
int g_short_or = 1 || (1 / 0);
int g_short_cond = 0 ? (2147483647 + 1) : 42;
int g_cast = (unsigned char)300;
int arr_short[(0 && (2147483647 + 1)) + (1 || (1 / 0)) + 2];

int main(void) {
  ASSERT(2147483647, E_INT_MAX);
  ASSERT(-2147483647 - 1, E_INT_MIN);
  ASSERT(2147483647, E_ADD_EDGE);
  ASSERT(-2147483647 - 1, E_SUB_EDGE);
  ASSERT(2147483646, E_MUL_EDGE);
  ASSERT(2147483647, E_NEG_EDGE);
  ASSERT(-2147483647, E_DIV_EDGE);
  ASSERT(0, E_MOD_EDGE);
  ASSERT(1073741824, E_SHIFT_EDGE);
  ASSERT(-2, E_RIGHT_NEG);
  ASSERT(0, E_SHORT_AND);
  ASSERT(1, E_SHORT_OR);
  ASSERT(7, E_SHORT_COND);
  ASSERT(9, E_SHORT_COND2);
  ASSERT(1, E_UADD);
  ASSERT(1, E_USUB);
  ASSERT(1, E_UMUL);
  ASSERT(1, E_UNEG);
  ASSERT(1, E_USHIFT);
  ASSERT(1, E_ULEFT);
  ASSERT(1, E_UCAST);
  ASSERT(1, E_UCAST2);
  ASSERT(1, E_UCAST3);

  ASSERT(2147483647, g_add_ok);
  ASSERT(-2147483647 - 1, g_sub_ok);
  ASSERT(2147483646, g_mul_ok);
  ASSERT(2147483647, g_neg_ok);
  ASSERT(-2147483647, g_div_ok);
  ASSERT(0, g_mod_ok);
  ASSERT(1, g_long_max == 9223372036854775807LL);
  ASSERT(1, g_long_min == -9223372036854775807LL - 1);
  ASSERT(1, g_long_add == 9223372036854775807LL);
  ASSERT(1, g_long_mul == 9223372036854775806LL);
  ASSERT(1, g_long_neg == 9223372036854775807LL);
  ASSERT(0, g_uadd);
  ASSERT(1, g_usub == 4294967295u);
  ASSERT(1, g_uneg == 4294967295u);
  ASSERT(1, g_ulong_sub == 18446744073709551615UL);
  ASSERT(0, g_short_and);
  ASSERT(1, g_short_or);
  ASSERT(42, g_short_cond);
  ASSERT(44, g_cast);
  ASSERT(3, sizeof(arr_short) / sizeof(arr_short[0]));

  printf("OK\n");
  return 0;
}
