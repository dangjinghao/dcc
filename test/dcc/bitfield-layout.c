#include "test.h"

struct S {
  char a;
  unsigned : 0;
  char b;
};

struct Trailing {
  char a;
  unsigned : 0;
};

union U {
  unsigned : 0;
  char c;
};

static struct S g = {1, 2};

static struct {
  unsigned : 0;
  unsigned : 2;
  unsigned value : 4;
} mixed = {7};

static struct S bump(struct S s) {
  s.a += 3;
  s.b += 4;
  return s;
}

int main(void) {
  ASSERT(7, mixed.value);
  ASSERT(5, (int)sizeof(struct S));
  ASSERT(1, (int)_Alignof(struct S));

  struct S s = {5, 6};
  ASSERT(5, s.a);
  ASSERT(6, s.b);
  ASSERT(4, (int)((unsigned long)&s.b - (unsigned long)&s));
  ASSERT(1, g.a);
  ASSERT(2, g.b);

  struct S arr[2] = {{1, 2}, {3, 4}};
  ASSERT(10, (int)sizeof(arr));
  ASSERT(5, (int)((unsigned long)&arr[1] - (unsigned long)&arr[0]));
  ASSERT(3, arr[1].a);
  ASSERT(4, arr[1].b);

  ASSERT(4, (int)sizeof(struct Trailing));
  ASSERT(1, (int)_Alignof(struct Trailing));

  ASSERT(1, (int)sizeof(union U));
  ASSERT(1, (int)_Alignof(union U));
  union U u = {7};
  ASSERT(7, u.c);

  struct S r = bump(s);
  ASSERT(8, r.a);
  ASSERT(10, r.b);

  printf("OK\n");
  return 0;
}
