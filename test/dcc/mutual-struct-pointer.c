#include "test.h"

struct A;
struct B;
struct A *early_a;
struct B *early_b;

struct A {
  struct B *b;
  int a;
};

struct B {
  struct A *a;
  int b;
};

int main(void) {
  // The tag and the ordinary identifier occupy separate namespaces.
  struct A A = {0, 3};
  struct B b = {&A, 4};
  A.b = &b;
  early_a = &A;
  early_b = &b;
  ASSERT(3, early_a->a);
  ASSERT(4, early_b->b);
  ASSERT(4, early_a->b->b);
  ASSERT(3, early_b->a->a);
  ASSERT(16, sizeof(struct A));
  ASSERT(16, sizeof *early_a);
  ASSERT(16, sizeof(struct B));
  printf("OK\n");
  return 0;
}
