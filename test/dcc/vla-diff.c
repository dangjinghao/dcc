#include "test.h"

int main() {
  int n = 3;
  int a[5][n];
  int (*p)[n] = a;
  int (*q)[n] = p + 2;

  ASSERT(2, q - p);
  ASSERT(-2, p - q);

  printf("OK\n");
}
