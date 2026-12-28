#include "test.h"

#define EQ(a, b) ASSERT(1, __builtin_types_compatible_p(a, b))
#define NE(a, b) ASSERT(0, __builtin_types_compatible_p(a, b))

typedef const int CI;
typedef CI *CIP;
typedef _Atomic int AI;
typedef int *IP;
typedef int A[3];

int proto_qual(const int);
int proto_qual(int x) { return x + 1; }

int bracket_params(int a[const 3], int b[static restrict 2]) {
  return a[0] + b[0];
}

int main() {
  const int ci = 1;
  volatile int vi = 2;
  int zero = 0;
  int *const cpi = &zero;
  int *volatile vpi = &zero;
  int *restrict rpi = &zero;
  ASSERT(3, ci + vi);
  ASSERT(1, cpi == vpi);
  ASSERT(0, rpi == 0);
  ASSERT(1, _Generic(ci, int: 1, default: 0));
  ASSERT(1, _Generic(&ci, const int *: 1, default: 0));
  ASSERT(1, _Generic(1 ? &ci : &vi, const volatile int *: 1, default: 0));

  EQ(const int, int);
  EQ(volatile int, int);
  EQ(int *const, int *);
  EQ(int *const volatile, int *);
  NE(const int *, int *);
  NE(volatile int *, int *);
  NE(int *restrict *, int **);
  NE(const int *const, int *);
  EQ(const int *const, const int *);
  EQ(CIP, const int *);
  NE(CIP, int *);
  EQ(const A, const int[3]);
  NE(const A *, A *);

  CI ci2 = 5;
  CIP pci = &ci2;
  ASSERT(5, *pci);
  IP ip = &zero;
  const IP cip = ip;
  ASSERT(0, *cip);

  EQ(_Atomic int, _Atomic(int));
  EQ(_Atomic int, AI);
  EQ(_Atomic int, int);
  EQ(_Atomic(int *), int *_Atomic);
  NE(_Atomic int *, _Atomic(int *));
  NE(_Atomic int *, int *);
  NE(_Atomic(int *) *, int **);

  _Atomic int a = 5;
  ASSERT(1, _Generic(a, int: 1, default: 0));
  AI *pa = &a;
  ASSERT(5, a);
  *pa = 9;
  ASSERT(9, a);
  *pa += 4;
  ASSERT(13, a);
  (*pa)++;
  ASSERT(14, a);
  a *= 3;
  ASSERT(42, a);

  int arr[4] = {10, 20, 30, 40};
  int *raw = arr;
  _Atomic(int *) ap = arr;
  ASSERT(10, *ap);
  ap += 2;
  ASSERT(30, *ap);
  ASSERT(2, (int)(ap - raw));
  ap -= 1;
  ASSERT(20, *ap);
  _Atomic(int *) ap2 = arr;
  ASSERT(10, *ap2++);
  ASSERT(20, *ap2);
  int *_Atomic ap3 = arr;
  ap3++;
  ASSERT(20, *ap3);
  EQ(typeof(ap), typeof(ap3));
  EQ(typeof(ap), typeof(raw));

  ASSERT(3, proto_qual(2));
  int x[3] = {4, 0, 0};
  int y[2] = {5, 0};
  ASSERT(9, bracket_params(x, y));

  printf("OK\n");
  return 0;
}
