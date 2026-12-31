#include "test.h"

static int check_array_bound(int n, int a[][n]) {
  return sizeof *a != n * sizeof(int) || a[1][n - 1] != 9;
}

static int check_pointer_bound(int n, int (*p)[n]) {
  return sizeof *p != n * sizeof(int);
}

static int eval_bound(int n, int a[++n]) {
  return n;
}

static int check_later_bound(int n, int a[n][n], int b[sizeof *a]) {
  return sizeof *a != n * sizeof(int);
}

static int seen;

static int check_bound_side_effect(int n, int a[n][n],
                                   int b[(seen += sizeof *a)]) {
  return seen != n * sizeof(int) || sizeof *a != n * sizeof(int);
}

int proto_bound(int n, int a[][n]);
int proto_bound(int n, int a[][n]) {
  return sizeof *a != n * sizeof(int) || a[1][n - 1] != 9;
}

int main(void) {
  int matrix[2][2] = {{1, 2}, {3, 9}};
  int data[2 * sizeof(int)];
  ASSERT(0, check_array_bound(2, matrix));
  ASSERT(0, check_pointer_bound(2, matrix));
  ASSERT(3, eval_bound(2, data));
  ASSERT(0, check_later_bound(2, matrix, data));
  seen = 0;
  ASSERT(0, check_bound_side_effect(2, matrix, data));
  ASSERT(2 * sizeof(int), seen);
  ASSERT(0, proto_bound(2, matrix));
  printf("OK\n");
  return 0;
}
