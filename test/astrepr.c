int f(int x) { return x + 1; }

struct S {
  int a;
  long b;
};

int g(int n) {
  int arr[2] = {1, 2};
  struct S s = {3, 4};
  int vla[n];
  vla[0] = n;
  return arr[1] + s.a + vla[0];
}

void comma(int a, int b, int c) { a, b, c; }

int no_proto();
int fixed_zero(void);
int variadic(int, ...);
int ellipsis_only(...);
