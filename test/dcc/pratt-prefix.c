#include "test.h"

struct Point {
  int x;
  int y;
};

struct Wrap {
  int vals[3];
};

typedef int (*int_fn)(int);

struct FnBox {
  int_fn fn;
  int base;
};

static int calls;

static int bump(void) {
  calls++;
  return 7;
}

static int inc(int x) { return x + 1; }
static int twice(int x) { return x * 2; }
static int_fn pick(int_fn fn) { return fn; }
static int_fn get_inc(void) { return inc; }

// Global compound literals are anonymous static objects.
struct Point *global_point = &(struct Point){7, 8};

int main() {
  int a[3] = {10, 20, 30};
  int *p = a;

  // *p++ parses as *(p++).
  ASSERT(10, *p++);
  ASSERT(1, p == a + 1);
  ASSERT(20, *p);

  // (*p)++ increments the pointee, not the pointer.
  p = a;
  ASSERT(10, (*p)++);
  ASSERT(11, a[0]);
  ASSERT(0, p == a + 1);

  // ++*p parses as ++(*p).
  p = a + 1;
  ASSERT(21, ++*p);
  ASSERT(21, a[1]);

  // Prefix/postfix chains mix with parentheses.
  p = a;
  ASSERT(11, (*p++)--);
  ASSERT(10, a[0]);
  ASSERT(1, p == a + 1);

  // Casts bind tighter than binary operators and looser than postfix.
  int v = 4;
  ASSERT(4, (int)v++);
  ASSERT(5, v);
  int vals[2] = {5, 6};
  int *pv = vals;
  ASSERT(5, (int)*pv++);
  ASSERT(1, pv == vals + 1);
  ASSERT(45, (unsigned char)300 + 1);
  ASSERT(7, (int)3 + 4);
  ASSERT(1, (long)(char)257);
  ASSERT(-3, -(int)3);
  ASSERT(-3, (int)-3);

  // sizeof and _Alignof take unary operands and do not evaluate them.
  calls = 0;
  ASSERT(sizeof(bump()), sizeof(int));
  ASSERT(0, calls);
  ASSERT(sizeof((int){bump()}), sizeof(int));
  ASSERT(0, calls);
  ASSERT(sizeof(int) * 3, (sizeof(int[]){1, 2, 3}));
  ASSERT(sizeof(int), (sizeof(struct Point){bump(), 2}.x));
  ASSERT(0, calls);
  ASSERT(_Alignof(int), (_Alignof(int[]){1, 2}));
  ASSERT(_Alignof(int), (_Alignof(struct Point){bump(), 2}.x));
  ASSERT(0, calls);
  int n = 3;
  ASSERT(sizeof n++, sizeof(int));
  ASSERT(3, n);
  ASSERT(_Alignof(int), _Alignof n++);
  ASSERT(3, n);
  ASSERT(5, sizeof(int) + 1);

  // Compound literals parse their type once and take postfix suffixes.
  ASSERT(7, ((struct Point){7, 8}.x));
  ASSERT(8, ((struct Point){7, 8}.y));
  ASSERT(20, ((int[]){10, 20, 30}[1]));
  ASSERT(6, ((struct Wrap){{4, 5, 6}}.vals[2]));
  ASSERT(12, ((struct FnBox){&twice, 10}.fn(6)));
  ASSERT(7, global_point->x);
  ASSERT(8, global_point->y);
  struct Point *local_point = &(struct Point){3, 4};
  local_point->x = 9;
  ASSERT(9, local_point->x);
  ASSERT(7, global_point->x);

  // Postfix call chains.
  ASSERT(8, get_inc()(7));
  ASSERT(10, pick(pick(inc))(9));

  // Member access chains with postfix ++ and ->.
  struct Point pts[2] = {{1, 2}, {3, 4}};
  struct Point *pp = pts;
  ASSERT(1, pp->x);
  ASSERT(2, pp++->y);
  ASSERT(3, pp->x);

  printf("OK\n");
  return 0;
}
