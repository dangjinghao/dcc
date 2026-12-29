#include "test.h"

// C11 6.7.6.2 [*] in prototype parameter arrays: unspecified-size VLA
// parameters that still decay, with qualifiers, to qualified pointers.
int named_star(int a[*]);
int unnamed_star(int [*]);
int const_star(int a[const *]);
int multi_star(int a[*][3]);
int pointer_star(int (*p)[*]);
int callback_star(int (*cb)(int a[*]), int v);
int const_star_outer(int a[const *][3]);
int pointer_const_star(int (* const p)[*]);
int sizeof_pointer_star(int a[sizeof(int (*)[*])]);

int callback_inc(int *x) { return *x + 1; }

int named_star(int *a) { return a[0]; }
int unnamed_star(int *a) { return a[1]; }
int const_star(int *const a) { return *a; }
int multi_star(int a[][3]) { return a[1][2]; }
int pointer_star(int (*p)[3]) { return (*p)[2]; }
int callback_star(int (*cb)(int *), int v) { return cb(&v); }
int const_star_outer(int (*const a)[3]) { return (*a)[1]; }
int pointer_const_star(int (*const p)[3]) { return (*p)[2]; }
int sizeof_pointer_star(int *a) { return a[0] + 1; }

// A nested callback prototype may use [*] inside a function definition.
int nested_callback(int (*cb)(int a[const *]), int *p) { return cb(p); }

int main() {
  int x[4] = {10, 20, 30, 40};
  int matrix[2][3] = {{1, 2, 3}, {4, 5, 6}};
  ASSERT(10, named_star(x));
  ASSERT(20, unnamed_star(x));
  ASSERT(10, const_star(x));
  ASSERT(6, multi_star(matrix));
  ASSERT(3, pointer_star(matrix));
  ASSERT(11, callback_star(callback_inc, 10));
  ASSERT(2, const_star_outer(matrix));
  ASSERT(3, pointer_const_star(matrix));
  ASSERT(31, sizeof_pointer_star(&x[2]));
  ASSERT(21, nested_callback(callback_inc, &x[1]));
  printf("OK\n");
  return 0;
}
