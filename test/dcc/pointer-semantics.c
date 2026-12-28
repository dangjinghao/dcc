#include "test.h"

#define EQ(a, b) ASSERT(1, __builtin_types_compatible_p(a, b))
#define TYPEOF_IS(expr, type) EQ(typeof(expr), type)

struct Stride {
  char c;
  long l;
};

int sample(int x) { return x + 1; }

int main() {
  int arr[6] = {10, 20, 30, 40, 50, 60};
  int *lo = arr;
  int *hi = arr + 4;

  // Signed pointer difference and LP64 ptrdiff_t result type.
  ASSERT(4, hi - lo);
  long neg = lo - hi;
  ASSERT(1, neg == -4L);
  ASSERT(1, neg < 0);
  TYPEOF_IS(hi - lo, long);
  ASSERT(sizeof(long), sizeof(hi - lo));

  // Qualifier-compatible pointers compare and subtract.
  const int *cp = arr + 3;
  volatile int *volp = arr + 1;
  int *mp = arr + 1;
  ASSERT(1, cp == arr + 3);
  ASSERT(1, cp > mp);
  ASSERT(1, volp == mp);
  ASSERT(1, volp <= mp);
  long qdiff = cp - mp;
  ASSERT(1, qdiff == 2L);
  ASSERT(1, mp - cp == -2L);
  TYPEOF_IS(cp - mp, long);

  // Integer on either side and array element stride.
  ASSERT(20, *(1 + lo));
  ASSERT(30, *(lo + 2));
  ASSERT(30, *(2 + lo));
  ASSERT(1, (long)((char *)(lo + 2) - (char *)lo) == 2L * (long)sizeof(int));
  TYPEOF_IS(2 + lo, int *);

  int mat[2][3] = {{1, 2, 3}, {4, 5, 6}};
  int (*row)[3] = mat;
  ASSERT(1, row + 1 == &mat[1]);
  ASSERT(1, (row + 1) - row);
  ASSERT(1, (long)((char *)(row + 1) - (char *)row) == 12L);

  struct Stride s[4];
  s[0].l = 7;
  s[3].l = 9;
  ASSERT(3, &s[3] - &s[0]);
  ASSERT(1, (long)((char *)&s[3] - (char *)&s[0]) ==
                3L * (long)sizeof(struct Stride));
  ASSERT(7, (&s[0] + 0)->l);

  // Pointer comparisons and null pointer constants.
  ASSERT(1, lo < hi);
  ASSERT(0, hi < lo);
  ASSERT(1, lo <= lo);
  ASSERT(1, hi >= lo);
  ASSERT(1, lo != hi);
  ASSERT(0, lo == hi);
  ASSERT(1, lo == arr);
  int *nullp = 0;
  ASSERT(1, nullp == 0);
  ASSERT(1, 0 == nullp);
  ASSERT(0, arr == 0);
  ASSERT(1, nullp == (2 - 2));
  ASSERT(1, nullp == (0 && 1 / 0));
  ASSERT(1, (0 && 1 / 0) == nullp);
  ASSERT(1, nullp == (void *)0);
  int *condp = 1 ? arr : (2 - 2);
  ASSERT(10, *condp);
  int *condp2 = 0 ? (void *)0 : arr;
  ASSERT(10, *condp2);

  // GNU void* arithmetic remains byte-based.
  char bytes[8] = {0};
  void *raw = bytes;
  ASSERT(1, raw + 1 == bytes + 1);
  ASSERT(1, (raw + 4) - 1 == bytes + 3);
  ASSERT(1, raw + 1 != raw);

  // Function pointers compare with null pointer constants and keep
  // byte-based GNU arithmetic.
  int (*fn)(int) = sample;
  int (*fn1)(int) = fn + 1;
  ASSERT(1, fn == sample);
  ASSERT(1, fn != 0);
  ASSERT(1, fn != (void *)0);
  ASSERT(1, fn != (2 - 2));
  ASSERT(1, fn1 != fn);
  ASSERT(1, (long)((char *)fn1 - (char *)fn) == 1L);
  ASSERT(1, (long)((char *)((fn + 2) - 1) - (char *)fn) == 1L);
  int (*nullfn)(int) = 0;
  ASSERT(1, nullfn == 0);
  ASSERT(1, nullfn == (void *)0);
  ASSERT(1, nullfn == (2 - 2));

  // VLA pointer stride uses the runtime element size.
  int width = 2;
  int grid[5][width];
  int (*rptr)[width] = grid;
  int (*qptr)[width] = rptr + 3;
  ASSERT(3, qptr - rptr);
  long vdiff = rptr - qptr;
  ASSERT(1, vdiff == -3L);
  ASSERT(1, vdiff < 0);
  ASSERT(1, (long)((char *)(rptr + 2) - (char *)rptr) ==
                2L * (long)width * (long)sizeof(int));
  ASSERT(2, (int (*)[width])(arr + 4) - (int (*)[width])arr);

  printf("OK\n");
  return 0;
}
