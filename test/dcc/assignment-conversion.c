#include "test.h"

struct Pair {
  int a;
  double b;
};

union Value {
  int i;
  double d;
};

struct Inner {
  int x;
};

struct Outer {
  struct Inner inner;
  int y;
};

union InnerUnion {
  struct Inner inner;
  int i;
};

struct UnionHolder {
  union InnerUnion u;
  int z;
};

int global_int = 3.9;
double global_double = 2;
int global_target;
_Bool from_fraction = 0.25;
_Bool from_address = &global_target;

int fixed_int(int x) { return x; }
double fixed_double(double x) { return x; }
int return_int(void) { return 3.9; }
double return_double(void) { return 7; }
int helper(int x) { return x; }

int main() {
  // Local and global initializers and assignments.
  int local_int = 4.9;
  double local_double = 5;
  ASSERT(4, local_int);
  ASSERT(3, global_int);
  ASSERT(1, local_double == 5.0);
  ASSERT(1, global_double == 2.0);
  local_int = 7.8;
  global_int = 6.7;
  ASSERT(7, local_int);
  ASSERT(6, global_int);

  // Fixed parameters and return values use assignment conversion.
  ASSERT(3, fixed_int(3.9));
  ASSERT(1, fixed_double(8) == 8.0);
  ASSERT(3, return_int());
  ASSERT(1, return_double() == 7.0);

  // Assignment expression result has the converted target type.
  int x = 0;
  ASSERT(8, (x = 8.9));
  ASSERT(8, x);
  double d = 0;
  ASSERT(1, (d = 2) == 2.0);

  // Const initialization converts to the target type.
  const int ci = 5.9;
  ASSERT(5, ci);

  // Volatile and atomic lvalues keep their storage type.
  volatile int vi = 1.9;
  ASSERT(4, (vi = 4.8));
  ASSERT(4, vi);
  _Atomic int ai = 2.9;
  ai = 7.4;
  ASSERT(7, ai);

  // Function/object pointers and null pointer constants to _Bool/pointers.
  int *p = 0;
  int *q = (void *)0;
  p = (void *)0;
  ASSERT(1, p == 0 && q == 0);
  _Bool from_function = helper;
  _Bool from_function_ptr = &helper;
  _Bool from_object_ptr = &global_target;
  _Bool from_null = p;
  ASSERT(1, from_function);
  ASSERT(1, from_function_ptr);
  ASSERT(1, from_object_ptr);
  ASSERT(0, from_null);
  ASSERT(1, from_fraction);
  ASSERT(1, from_address);
  volatile double zero = 0.0;
  _Bool nan_truth = zero / zero;
  ASSERT(1, nan_truth);

  // Struct and union copies.
  struct Pair s1 = {10, 2.5};
  struct Pair s2 = s1;
  struct Pair s3;
  s3 = s2;
  ASSERT(10, s3.a);
  ASSERT(1, s3.b == 2.5);
  union Value u1 = {42};
  union Value u2;
  u2 = u1;
  ASSERT(42, u2.i);
  union Value u3 = u2;
  ASSERT(42, u3.i);

  // Brace elision initializes nested aggregates member-wise unless the
  // expression has a compatible aggregate type.
  struct Inner inner = {4};
  struct Outer outer[1] = {inner, 6};
  ASSERT(4, outer[0].inner.x);
  ASSERT(6, outer[0].y);

  // A union whose first member is a struct.
  struct UnionHolder holder[1] = {inner, 7};
  ASSERT(4, holder[0].u.inner.x);
  ASSERT(7, holder[0].z);

  printf("OK\n");
  return 0;
}
