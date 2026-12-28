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

/* Expression metadata probes. */
void sem_var(int x) { x; }
void sem_deref(int *p) { *p; }
void sem_func_designator(void) { f; }
void sem_func_deref(int (*fp)(int)) { *fp; }
void sem_explicit(int x) { (long)x; }
long sem_implicit_int(int x) { return x; }
double sem_implicit_float(float x) { return x; }
void *sem_implicit_ptr(int *p) { return p; }
