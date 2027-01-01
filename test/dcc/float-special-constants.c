#include <math.h>
#include "test.h"

struct S {
  float f;
  double d;
  long double ld;
};

float gf_nan = 0.0f / 0.0f;
double gd_neg_inf = -1.0 / 0.0;
long double gld_pos_inf = -1.0L / -0.0L;
struct S gs = {NAN, INFINITY, -0.0L};

static void test_local(void) {
  static float lf = 1.0f / -0.0f;
  static double ld_nan = 0.0 / 0.0;
  static long double lld = -0.0L;
  static struct S ls = {NAN, -INFINITY, INFINITY};
  ASSERT(1, lf == -INFINITY && ld_nan != ld_nan && !(ld_nan == ld_nan));
  ASSERT(1, lld == 0.0L && 1.0L / lld < 0.0L);
  ASSERT(1, ls.f != ls.f && ls.d == -INFINITY && ls.ld == INFINITY);
}

int main(void) {
  ASSERT(1, gf_nan != gf_nan && !(gf_nan == gf_nan));
  ASSERT(1, gd_neg_inf == -INFINITY && gld_pos_inf == INFINITY);
  ASSERT(1, gs.f != gs.f && gs.d == INFINITY && gs.ld == 0.0L &&
                1.0L / gs.ld < 0.0L);
  test_local();
  printf("OK\n");
  return 0;
}
