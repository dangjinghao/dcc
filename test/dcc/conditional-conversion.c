#include "test.h"

#define EQ(a, b) ASSERT(1, __builtin_types_compatible_p(a, b))
#define TYPEOF_IS(expr, type) EQ(typeof(expr), type)

static int calls;
static int static_arr[2] = {11, 22};
static int static_cond_true = 1 ?: 9;
static int static_cond_false = 0 ?: 5;
static int static_cond_short = 1 ?: (1 / 0);
static double static_cond_double_true = 1 ?: 2.5;
static double static_cond_double_false = 0 ?: 2.5;
static unsigned int static_cond_unsigned = -1 ?: 0U;
static int *static_ptr_cond = static_arr ?: &static_arr[1];
static int *static_ptr_false = (int *)0 ?: &static_arr[1];
static int *static_ptr_null = 0 ?: &static_arr[1];
static void *static_void_ptr = static_arr ?: (void *)&static_arr[1];

static int cond_once(int value) {
  calls++;
  return value;
}

static int branch_once(int value) {
  calls++;
  return value;
}

int main() {
  ASSERT(1, static_cond_true == 1);
  ASSERT(5, static_cond_false);
  ASSERT(1, static_cond_short == 1);
  ASSERT(1, static_cond_double_true == 1.0);
  ASSERT(1, static_cond_double_false == 2.5);
  ASSERT(1, static_cond_unsigned == (unsigned)-1);
  ASSERT(11, *static_ptr_cond);
  ASSERT(22, *static_ptr_false);
  ASSERT(22, *static_ptr_null);
  ASSERT(1, static_void_ptr == (void *)static_arr);

  // Arithmetic conditionals use usual arithmetic conversions.
  int flag = 1;
  TYPEOF_IS(flag ? 1 : 2.5, double);
  TYPEOF_IS(flag ? 1 : 2U, unsigned int);
  ASSERT(1, (flag ? 1 : 2.5) == 1.0);
  flag = 0;
  ASSERT(1, (flag ? 1 : 2.5) == 2.5);
  flag = 1;
  ASSERT(1, (flag ? -1 : 0U) > 0);

  // Composite pointer types and pointed-to qualifiers are merged.
  int a[3] = {10, 20, 30};
  int (*incomplete)[] = &a;
  int (*complete)[3] = &a;
  flag = 1;
  TYPEOF_IS(flag ? incomplete : complete, int (*)[3]);
  ASSERT(12, sizeof(*(flag ? incomplete : complete)));
  ASSERT(20, (*(flag ? incomplete : complete))[1]);
  flag = 0;
  ASSERT(30, (*(flag ? incomplete : complete))[2]);

  const int ci = 7;
  volatile int vi = 8;
  flag = 1;
  TYPEOF_IS(flag ? &ci : &vi, const volatile int *);
  const volatile int *cvp = flag ? &ci : &vi;
  ASSERT(7, *cvp);
  flag = 0;
  cvp = flag ? &ci : &vi;
  ASSERT(8, *cvp);

  _Atomic int *atomic_ptr = 0;
  const _Atomic int *const_atomic_ptr = 0;
  void *void_ptr = 0;
  TYPEOF_IS(flag ? atomic_ptr : const_atomic_ptr, const _Atomic int *);
  TYPEOF_IS(flag ? atomic_ptr : void_ptr, void *);

  // Null pointer constants take the other pointer operand's type.
  int *p = &a[1];
  flag = 1;
  TYPEOF_IS(flag ? p : 0, int *);
  TYPEOF_IS(flag ? p : (void *)0, int *);
  ASSERT(20, *(flag ? p : (void *)0));
  flag = 0;
  TYPEOF_IS(flag ? 0 : p, int *);
  ASSERT(1, (flag ? p : 0) == 0);
  int *nullp = flag ? p : (2 - 2);
  ASSERT(1, nullp == 0);
  ASSERT(20, *(flag ? (void *)0 : p));

  // void* conditional results merge qualifiers from the object pointer.
  void *raw = a;
  flag = 1;
  TYPEOF_IS(flag ? p : raw, void *);
  void *merged = flag ? p : raw;
  ASSERT(20, *(int *)merged);
  flag = 0;
  merged = flag ? p : raw;
  ASSERT(10, *(int *)merged);
  const int *cp = a;
  TYPEOF_IS(flag ? cp : raw, const void *);

  // Condition and selected branch each run once.
  calls = 0;
  ASSERT(2, cond_once(0) ? branch_once(1) : branch_once(2));
  ASSERT(2, calls);
  calls = 0;
  ASSERT(1, cond_once(1) ? branch_once(1) : branch_once(2));
  ASSERT(2, calls);

  // GNU a ?: b evaluates the condition once and converts the common type.
  calls = 0;
  ASSERT(7, cond_once(7) ?: branch_once(9));
  ASSERT(1, calls);
  calls = 0;
  ASSERT(9, cond_once(0) ?: branch_once(9));
  ASSERT(2, calls);
  int zero = 0;
  TYPEOF_IS(zero ?: 2.5, double);
  ASSERT(1, (zero ?: 2.5) == 2.5);
  int once = 5;
  ASSERT(6, ++once ?: 99);
  ASSERT(6, once);
  int seven = 7;
  TYPEOF_IS(seven ?: 2.5, double);
  ASSERT(1, (seven ?: 2.5) == 7.0);
  int neg = -1;
  TYPEOF_IS(neg ?: 0U, unsigned int);
  ASSERT(1, (neg ?: 0U) == (unsigned)-1);
  int *gp = &a[1];
  TYPEOF_IS(gp ?: &a[2], int *);
  ASSERT(20, *(gp ?: &a[2]));
  TYPEOF_IS((int *)0 ?: gp, int *);
  ASSERT(20, *((int *)0 ?: gp));
  TYPEOF_IS(0 ?: gp, int *);
  ASSERT(1, (0 ?: gp) == gp);

  printf("OK\n");
  return 0;
}
