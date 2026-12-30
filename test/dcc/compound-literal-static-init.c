#include "test.h"

struct S {
  unsigned char a, b, c[2];
};
struct V {
  struct S s;
  char tag[3];
  int n;
};
struct Empty {};
struct EWrap {
  int a;
  struct Empty e;
  int b;
};
union U {
  int i;
  unsigned char c[4];
};
struct UWrap {
  union U u;
  int tail;
};
struct Reloc {
  int (*fn)(int);
  char *text;
  int *ptr;
};

static int bump(int x) { return x + 1; }
int reloc_target = 77;

struct S gs = ((struct S){1, 2, {3, 4}});
struct V gv = (struct V){{5, 6, {7, 8}}, "hi", 9};
struct V gv2 = {(struct S){10, 11, {12, 13}}, "ok", 14};
struct EWrap ge = {1, (struct Empty){}, 2};
struct Empty gempty = (struct Empty){};
union U gu = (union U){.c = {20, 21, 22, 23}};
struct UWrap guw = {(union U){.i = 1234}, 15};
struct Reloc greloc = (struct Reloc){bump, "reloc", &reloc_target};

int main(void) {
  ASSERT(1, gs.a);
  ASSERT(2, gs.b);
  ASSERT(3, gs.c[0]);
  ASSERT(4, gs.c[1]);

  ASSERT(5, gv.s.a);
  ASSERT(7, gv.s.c[0]);
  ASSERT('h', gv.tag[0]);
  ASSERT(9, gv.n);

  ASSERT(10, gv2.s.a);
  ASSERT(13, gv2.s.c[1]);
  ASSERT('o', gv2.tag[0]);
  ASSERT(14, gv2.n);

  ASSERT(1, ge.a);
  ASSERT(2, ge.b);
  ASSERT(20, gu.c[0]);
  ASSERT(21, gu.c[1]);
  ASSERT(22, gu.c[2]);
  ASSERT(23, gu.c[3]);
  ASSERT(1234, guw.u.i);
  ASSERT(15, guw.tail);

  ASSERT(5, greloc.fn(4));
  ASSERT(0, strcmp(greloc.text, "reloc"));
  ASSERT(77, *greloc.ptr);

  // Automatic copies and address-taking still use runtime objects.
  struct S local = (struct S){40, 41, {42, 43}};
  ASSERT(42, local.c[0]);
  struct S *lp = &(struct S){50, 51, {52, 53}};
  ASSERT(53, lp->c[1]);

  printf("OK\n");
  return 0;
}
