#include "test.h"

enum {
  E_CAST_FLOAT = (int)1.5,
  E_MOD = -7 % 4,
  E_SHORT = (0 && (1 / 0)) + (1 || (1 / 0)),
  E_COND = 0 ? (1 / 0) : 5,
};

int f(void);
int g_short_call = 0 && f();
int mod[10 % 3];
int g_mod = -7 % 3;
int g_short = (0 && (1 / 0)) + (1 || (1 / 0));
int g_cond = 0 ? (1 / 0) : 9;
int g_float_ice = (int)(1.5 + 2.5);
int g_comma = (1, 3);
char g_arr_comma[(1, 3)];
char g_ptr_array[(int *)0 + 2];
int *g_null = (void *)(0 && (1 / 0));

struct BF {
  unsigned bits : E_COND;
};

int main() {
  int n = 4;
  int vla[n];
  vla[3] = 7;
  int once_n = 4;
  int vla_once[once_n++ % 5 + 1];
  vla_once[4] = 13;
  char local[(int)1.5 + 1];
  struct BF bf = {0};
  bf.bits = 31;

  ASSERT(1, E_CAST_FLOAT);
  ASSERT(-3, E_MOD);
  ASSERT(1, E_SHORT);
  ASSERT(5, E_COND);
  ASSERT(sizeof(int), sizeof(mod));
  ASSERT(-1, g_mod);
  ASSERT(0, g_short_call);
  ASSERT(5, once_n);
  ASSERT(5 * sizeof(int), sizeof(vla_once));
  ASSERT(13, vla_once[4]);
  ASSERT(1, g_short);
  ASSERT(9, g_cond);
  ASSERT(4, g_float_ice);
  ASSERT(3, g_comma);
  ASSERT(3, sizeof(g_arr_comma));
  ASSERT(8, sizeof(g_ptr_array));
  ASSERT(2, sizeof(local));
  ASSERT(1, g_null == 0);
  ASSERT(31, bf.bits);
  ASSERT(7, vla[3]);

  double fval = 3.5;
  int dyn[(int)(fval + 1.5)];
  ASSERT(5, sizeof(dyn) / sizeof(dyn[0]));

  int sw = 0;
  switch (-3) {
  case E_MOD:
    sw = 1;
    break;
  }
  ASSERT(1, sw);

  printf("OK\n");
  return 0;
}
