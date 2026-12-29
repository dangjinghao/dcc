#include "test.h"

#define EQ(a, b) ASSERT(1, __builtin_types_compatible_p(a, b))
#define TYPEOF_IS(expr, type) EQ(typeof(expr), type)

static int calls;

static int cond_once(int value) {
  calls++;
  return value;
}

static int branch_once(int value) {
  calls++;
  return value;
}

int main() {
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

  printf("OK\n");
  return 0;
}
