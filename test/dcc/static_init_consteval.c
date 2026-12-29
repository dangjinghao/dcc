#include "test.h"

int add1(int x) { return x + 1; }

int g_arr[4] = {1, 2, 3, 4};
int *g_p = &g_arr[2];
int *g_p2 = g_arr + 3;
long g_addr = (long)&g_arr[1];
char *g_str = "abc" + 1;
const char *g_lit = "hello";
int (*g_fn)(int) = add1;

int g_eq = &g_arr[1] == g_arr + 1;
int g_ne = &g_arr[0] != &g_arr[1];
int g_boolp = (int)(_Bool)&g_arr[0];

unsigned g_uadd = 0xffffffffu + 1u;
int g_uadd_wrap = (0xffffffffu + 1u) == 0;
unsigned char g_uchar = (unsigned char)300;
int g_signed = (int)0xffffffffu;
int g_shr = -8 >> 1;
long g_lshr = 0x7fffffffffffffffL >> 1;
unsigned g_ushr = 0x80000000u >> 31;
int g_div = -7 / 3;
int g_mod = -7 % 3;
double g_double = 1.0 / 3.0;
float g_float = 2.0f * 3.5f;
int g_fcmp = (1.5 == 3.0 / 2.0) && (0.5 < 1.0) && (2.0 >= 2.0);
int g_short = (0 && (1 / 0)) + (1 || (1 / 0));
int g_cond = 1 ? 7 : (1 / 0);

struct S {
  char c;
  int x;
  int arr[2];
  union {
    int i;
    short s;
  } u;
};
struct S g_s = {.c = 'A', .x = 10, .arr = {20, 30}, .u.s = 7};

union U {
  int i;
  double d;
  unsigned char bytes[4];
};
union U g_u = {.bytes = {1, 2, 3, 4}};

struct BF {
  unsigned a : 3;
  unsigned b : 5;
  unsigned c : 9;
};
struct BF g_bf = {.a = 10, .b = 31, .c = 300};

struct BFMixed {
  unsigned a : 4;
  unsigned b : 6;
  double d;
  float f;
};
struct BFMixed g_bfm = {.a = 9, .b = 33, .d = 1.25, .f = 2.5f};

int local_static_test(void) {
  static int x = 3 * 4 + 2;
  static int arr[] = {5, 6, 7};
  static char str[] = "xy";
  static int *p = &arr[1];
  static int *q = (int *)((char *)&arr[2] - sizeof(int));
  static struct S s = {.c = 'Z', .x = 9, .arr = {11, 12}, .u.i = 13};
  static union U u = {.bytes = {4, 3, 2, 1}};
  static double d = 7.0 / 2.0;
  x++;
  return x + arr[0] + *p + *q + str[1] + s.x + s.arr[1] + s.u.i + u.bytes[0] +
         (int)d;
}

int local_static_label_test(void) {
  static void *target = &&here;
  goto *target;
here:
  return 42;
}

int main() {
  ASSERT(3, *g_p);
  ASSERT(4, *g_p2);
  ASSERT(1, g_addr == (long)&g_arr[1]);
  ASSERT(0, strcmp(g_str, "bc"));
  ASSERT(0, strcmp(g_lit, "hello"));
  ASSERT(5, g_fn(4));
  ASSERT(1, g_eq);
  ASSERT(1, g_ne);
  ASSERT(1, g_boolp);

  ASSERT(0, g_uadd);
  ASSERT(1, g_uadd_wrap);
  ASSERT(44, g_uchar);
  ASSERT(-1, g_signed);
  ASSERT(-4, g_shr);
  ASSERT(1, g_lshr == 0x3fffffffffffffffL);
  ASSERT(1, g_ushr);
  ASSERT(-2, g_div);
  ASSERT(-1, g_mod);
  ASSERT(1, g_double > 0.333 && g_double < 0.334);
  ASSERT(7, g_float);
  ASSERT(1, g_fcmp);
  ASSERT(1, g_short);
  ASSERT(7, g_cond);

  ASSERT('A', g_s.c);
  ASSERT(10, g_s.x);
  ASSERT(20, g_s.arr[0]);
  ASSERT(30, g_s.arr[1]);
  ASSERT(7, g_s.u.s);
  ASSERT(1, g_u.bytes[0]);
  ASSERT(2, g_u.bytes[1]);
  ASSERT(3, g_u.bytes[2]);
  ASSERT(4, g_u.bytes[3]);

  ASSERT(2, g_bf.a);
  ASSERT(31, g_bf.b);
  ASSERT(300, g_bf.c);

  ASSERT(9, g_bfm.a);
  ASSERT(33, g_bfm.b);
  ASSERT(1, g_bfm.d == 1.25);
  ASSERT(1, g_bfm.f == 2.5f);

  // x increments once, so second call's contribution is one larger.
  int first = local_static_test();
  int second = local_static_test();
  ASSERT(first + 1, second);
  ASSERT(42, local_static_label_test());

  printf("OK\n");
  return 0;
}
