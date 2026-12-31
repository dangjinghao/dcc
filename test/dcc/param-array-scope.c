#include "test.h"

typedef long n;

void bump(int n, int a[n]);
void bump(int n, int a[n]) {
  a[0] += n;
  a[n - 1] += n * 2;
}

n global_after_prototype;

int call_nested(int n, int (*cb)(int a[n]));
int call_nested(int n, int (*cb)(int a[n])) {
  int data[4] = {1, 2, 3, 4};
  return cb(data) + n;
}

static int sum_ends(int *a) { return a[0] + a[3]; }

int main(void) {
  int values[4] = {10, 20, 30, 40};
  bump(4, values);
  ASSERT(14, values[0]);
  ASSERT(48, values[3]);
  ASSERT(8, sizeof(n));
  ASSERT(8, sizeof global_after_prototype);
  ASSERT(9, call_nested(4, sum_ends));
  printf("OK\n");
  return 0;
}
