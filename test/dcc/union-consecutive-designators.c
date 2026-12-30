#include "test.h"

union U {
  struct {
    int a, b;
  };
  int x;
};

union U gu = {.b = 8, .a = 7,};
union U gu_switch = {.b = 8, .x = 2, .a = 7};

struct A {
  union {
    struct {
      int a, b;
    };
    int x;
  };
};

struct A ga = {.b = 4, .a = 3,};
struct A ga_switch = {.b = 4, .x = 1, .a = 3};

struct Outer {
  union U u;
  int tail;
};

struct Outer go = {.u.b = 8, .u.a = 7, .tail = 9};
struct Outer go_switch = {.u.b = 8, .u.x = 2, .u.a = 7, .tail = 5};

union P {
  int i;
  int j;
};

union P gp[] = {11};
union P gp_brace = {12};

int main(void) {
  ASSERT(7, gu.a);
  ASSERT(8, gu.b);
  ASSERT(7, gu_switch.a);
  ASSERT(0, gu_switch.b);

  union U lu = {.b = 8, .a = 7,};
  union U lu_switch = {.b = 8, .x = 2, .a = 7};
  ASSERT(7, lu.a);
  ASSERT(8, lu.b);
  ASSERT(7, lu_switch.a);
  ASSERT(0, lu_switch.b);

  ASSERT(3, ga.a);
  ASSERT(4, ga.b);
  ASSERT(3, ga_switch.a);
  ASSERT(0, ga_switch.b);

  ASSERT(7, go.u.a);
  ASSERT(8, go.u.b);
  ASSERT(9, go.tail);
  ASSERT(7, go_switch.u.a);
  ASSERT(0, go_switch.u.b);
  ASSERT(5, go_switch.tail);

  struct Outer lo = {.u.b = 8, .u.a = 7, .tail = 9};
  struct Outer lo_switch = {.u.b = 8, .u.x = 2, .u.a = 7, .tail = 5};
  ASSERT(7, lo.u.a);
  ASSERT(8, lo.u.b);
  ASSERT(9, lo.tail);
  ASSERT(7, lo_switch.u.a);
  ASSERT(0, lo_switch.u.b);
  ASSERT(5, lo_switch.tail);

  ASSERT(11, gp[0].i);
  ASSERT(12, gp_brace.i);

  printf("OK\n");
  return 0;
}
