#include "test.h"

static int block_scope_check(void) {
  int value = 2;
  {
    void proto(int n, int a[n]);
    int n = 3;
    int a[2] = {4, 5};
    value += n + a[0] + (int)sizeof(n);
  }
  {
    void proto_tag(struct BlockOnly { int x; } *p);
    struct BlockOnly { long y; } local = {7};
    value += (int)local.y;
  }
  return value;
}

int main(void) {
  ASSERT(20, block_scope_check());
  printf("OK\n");
  return 0;
}
