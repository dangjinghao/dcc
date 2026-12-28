#include "test.h"

typedef int (*fn_t)(int);
typedef int (*row_t)[3];

struct Box {
  int a[2][3];
};

struct GlobalArray {
  int a[4];
};

struct GlobalArray g = {{1, 2, 3, 4}};
int *p = g.a + 2;

int add1(int x) { return x + 1; }

int cell = 41;
int side_effects;
int *next_cell(void) {
  side_effects++;
  return &cell;
}

int main() {
  ASSERT(3, *p);
  ASSERT(1, p == &g.a[2]);
  ASSERT(1, p == g.a + 2);

  int a[3] = {10, 20, 30};
  int (*pa)[3] = &a;
  ASSERT(10, (*pa)[0]);
  ASSERT(12, sizeof(*pa));
  ASSERT(10, pa[0][0]);
  ASSERT(1, pa == &a);
  ASSERT(1, __builtin_types_compatible_p(typeof(&a), int (*)[3]));

  int m[2][3] = {{1, 2, 3}, {4, 5, 6}};
  int (*pm)[2][3] = &m;
  row_t row = m;
  int *flat = m[0];
  ASSERT(4, (*pm)[1][0]);
  ASSERT(6, row[1][2]);
  ASSERT(3, flat[2]);
  ASSERT(24, sizeof(m));
  ASSERT(12, sizeof(m[0]));
  ASSERT(12, sizeof(*m));
  ASSERT(24, sizeof(typeof(m)));
  ASSERT(12, sizeof(typeof(m[0])));

  struct Box box;
  box.a[1][2] = 33;
  int *bp = box.a[1];
  ASSERT(33, bp[2]);
  ASSERT(24, sizeof(box.a));
  ASSERT(24, sizeof(typeof(box.a)));
  ASSERT(12, sizeof(box.a[0]));

  fn_t fp = add1;
  fn_t *pfp = &fp;
  ASSERT(1, __builtin_types_compatible_p(typeof(&fp), fn_t *));
  ASSERT(42, (*pfp)(41));
  ASSERT(42, fp(41));
  ASSERT(1, pfp == &fp);
  fn_t fp2 = &add1;
  ASSERT(1, fp2 == &add1);
  ASSERT(1, fp2 == add1);
  ASSERT(1, &*fp2 == fp2);
  ASSERT(42, (*&*fp2)(41));
  ASSERT(sizeof(fn_t), sizeof(typeof(fp)));

  int n = 3;
  int vla[n];
  vla[0] = 5;
  vla[1] = 6;
  vla[2] = 7;
  int *pv = vla;
  ASSERT(5, pv[0]);
  ASSERT(7, pv[2]);
  ASSERT(6, (*(&vla))[1]);
  ASSERT(12, sizeof(vla));
  ASSERT(12, sizeof(typeof(vla)));

  side_effects = 0;
  ASSERT(41, *next_cell());
  ASSERT(1, side_effects);
  int idx = 0;
  ASSERT(10, a[idx++]);
  ASSERT(1, idx);

  const volatile int cv = 4;
  volatile int v = 7;
  volatile int *vp = &v;
  ASSERT(4, cv);
  ASSERT(7, v);
  v = 11;
  int rv = *vp;
  ASSERT(11, rv);
  _Atomic int at = 9;
  ASSERT(9, at);
  int ra = at;
  ASSERT(9, ra);
  at = 19;
  ASSERT(38, at * 2);

  printf("OK\n");
  return 0;
}
