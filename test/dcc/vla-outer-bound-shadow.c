#include "test.h"

int main(void) {
  int a = 3;
  int sum = 0;
  {
    int a[a];
    ASSERT(12, sizeof a);
    for (int i = 0; i < 3; i++)
      a[i] = i + 1;
    sum = a[0] + a[1] + a[2];
  }
  ASSERT(3, a);
  ASSERT(6, sum);
  {
    int n = 4;
    {
      int n[n];
      n[0] = 7;
      n[3] = 9;
      ASSERT(16, sizeof n);
      sum += n[0] + n[3];
    }
    ASSERT(4, n);
  }
  ASSERT(22, sum);
  printf("OK\n");
  return 0;
}
