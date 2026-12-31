#include "test.h"

static int label_shadow(int x) {
  int y = 5;
  if (x)
    goto y;
  return y;
y:
  return y + x;
}

int main(void) {
  ASSERT(8, label_shadow(3));
  ASSERT(5, label_shadow(0));
  {
    int done = 0;
    if (!done)
      goto done;
    return 1;
  done:
    done = 2;
    ASSERT(2, done);
  }
  printf("OK\n");
  return 0;
}
