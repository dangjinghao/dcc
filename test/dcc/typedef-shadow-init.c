#include "test.h"

typedef long T;

static int inner_size(void) {
  int T = sizeof(T);
  {
    char T = (char)sizeof(T);
    if (T != 1)
      return 0;
  }
  return T;
}

int main(void) {
  ASSERT(8, sizeof(T));
  ASSERT(4, inner_size());
  {
    int T = sizeof(T);
    ASSERT(4, T);
    T = 9;
    ASSERT(9, T);
  }
  T outer = sizeof(T);
  ASSERT(8, outer);
  printf("OK\n");
  return 0;
}
