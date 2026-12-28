#include "test.h"

typedef enum { EA } E1;
typedef enum { EB } E2;

// Pointer declarations with incomplete/complete array types merge both ways.
extern int (*p)[];
extern int (*p)[3];

extern int (*q)[3];
extern int (*q)[];

typedef int Bad3(int (*)[2]);
int f(int (*)[3], int (*)[]);
int f(int (*)[], int (*)[4]);
typedef int Good(int (*)[3], int (*)[4]);
typedef int Bad1(int (*)[2], int (*)[4]);
typedef int Bad2(int (*)[3], int (*)[5]);
int g(int (*)[3]);
int g(int (*x)[]) {
  return __builtin_types_compatible_p(typeof(x), int (*)[2]);
}

int main() {
  ASSERT(12, sizeof(*p));
  ASSERT(12, sizeof(*q));
  ASSERT(1, __builtin_types_compatible_p(typeof(f), Good));
  ASSERT(0, __builtin_types_compatible_p(typeof(f), Bad1));
  ASSERT(0, __builtin_types_compatible_p(typeof(f), Bad2));
  ASSERT(1, g(0));
  ASSERT(0, __builtin_types_compatible_p(typeof(g), Bad3));

  // Conditional expression uses the composite pointer type.
  int a[3] = {10, 20, 30};
  int (*incomplete)[] = &a;
  int (*complete)[3] = &a;
  int flag = 1;
  ASSERT(12, sizeof(*(flag ? incomplete : complete)));
  int (*chosen)[3] = flag ? incomplete : complete;
  ASSERT(12, sizeof(*chosen));
  ASSERT(20, (*chosen)[1]);
  flag = 0;
  ASSERT(12, sizeof(*(flag ? incomplete : complete)));
  chosen = flag ? incomplete : complete;
  ASSERT(12, sizeof(*chosen));
  ASSERT(20, (*chosen)[1]);

  // Distinct enum types remain incompatible.
  ASSERT(0, __builtin_types_compatible_p(E1, E2));
  ASSERT(1, __builtin_types_compatible_p(E1, E1));

  printf("OK\n");
  return 0;
}
