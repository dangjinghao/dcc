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
int sem_array_data[3];
volatile int sem_volatile_data;
_Atomic int sem_atomic_data;

void sem_var(int x) { x; }
void sem_deref(int *p) { *p; }
void sem_func_designator(void) { f; }
void sem_func_deref(int (*fp)(int)) { *fp; }
void sem_array(void) { sem_array_data; }
void sem_vla(int n) {
  int data[n];
  data;
}
void sem_volatile(void) { sem_volatile_data; }
void sem_atomic(void) { sem_atomic_data; }
void sem_explicit(int x) { (long)x; }
long sem_implicit_int(int x) { return x; }
double sem_implicit_float(float x) { return x; }
void *sem_implicit_ptr(int *p) { return p; }
void sem_assign_volatile(void) { sem_volatile_data = 3.5; }
void sem_fixed_param(int x);
void sem_fixed_call(void) { sem_fixed_param(3.5); }

/* Arithmetic conversion probes. */
struct SemBitfields {
  unsigned int narrow : 3;
  unsigned int wide : 32;
};

void sem_shift(unsigned short x, unsigned long y) { x << y; }
void sem_add_int(int x, int y) { x + y; }
void sem_narrow_bitfield(struct SemBitfields *s) { +s->narrow; }
void sem_wide_bitfield(struct SemBitfields *s) { +s->wide; }

/* Compound assignment and conditional pointer conversion probes. */
void sem_compound_mul(int x, double y) { x *= y; }
void sem_cond_ptr(int flag, const int *p, volatile int *q) { flag ? p : q; }
void sem_cond_array_ptr(int flag, int (*p)[], int (*q)[3]) { flag ? p : q; }

/* Pointer semantics probes. */
void sem_ptr_diff(int *p, int *q) { p - q; }
void sem_ptr_cmp(int *p, int *q) { p < q; }

/* Nested switch traversal probes: case_next/default_case are auxiliary links. */
int sem_nested_switch(int x, int y) {
  switch (x) {
  case 1:
    switch (y) {
    case 2:
      return 3;
    default:
      return 4;
    }
  case 6:
    break;
  default:
    return 5;
  }
  return 0;
}

double sem_double_literal(void) { return 1.25; }
