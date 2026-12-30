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

/* Argument-list separation probes. */
int arg_many(int, int, int, int, int, int);
int arg_pair(int, int);

void sem_empty_args(void) { fixed_zero(); }
void sem_many_args(void) { arg_many(1, 2, 3, 4, 5, 6); }
void sem_nested_args(void) { arg_pair(arg_pair(1, 2), arg_pair(3, 4)); }
void sem_fixed_many(int, double, char, short, long, float);
void sem_fixed_many_call(void) { sem_fixed_many(1.5, 2, 3, 4, 5, 6); }
void sem_variadic_promote(float f, unsigned char c) { variadic(1, f, c, 2.5f); }

/* Builtin expect operand probes. */
long sem_builtin_expect(int x) { return __builtin_expect(x, 0); }

/* SysV ABI classification and __builtin_reg_class probes. */
struct AbiMixedIS { int i; double d; };
struct AbiMixedSI { double d; int i; };
struct AbiNestedElem { float f; };
struct AbiNestedArray { struct AbiNestedElem a[2]; int b; };
struct __attribute__((packed)) AbiPacked { char c; int x; };
struct AbiPadding { int x; } __attribute__((aligned(16)));
struct AbiBitfield { unsigned long long a : 3; unsigned long long b : 4; };
struct AbiBitfieldHi { unsigned long long a; unsigned long long b : 4; };
struct AbiLongDouble { long double x; };

struct AbiMixedIS abi_type_mixed_is;
struct AbiMixedSI abi_type_mixed_si;
struct AbiNestedArray abi_type_nested_array;
struct AbiPacked abi_type_packed;
struct AbiPadding abi_type_padding;
struct AbiBitfield abi_type_bitfield;
struct AbiBitfieldHi abi_type_bitfield_hi;
struct AbiLongDouble abi_type_long_double;

int abi_reg_int(void) { return __builtin_reg_class(int); }
int abi_reg_double(void) { return __builtin_reg_class(double); }
int abi_reg_long_double(void) { return __builtin_reg_class(long double); }
int abi_reg_mixed_is(void) { return __builtin_reg_class(struct AbiMixedIS); }
int abi_reg_mixed_si(void) { return __builtin_reg_class(struct AbiMixedSI); }
int abi_reg_nested_array(void) {
  return __builtin_reg_class(struct AbiNestedArray);
}
int abi_reg_packed(void) { return __builtin_reg_class(struct AbiPacked); }
int abi_reg_padding(void) { return __builtin_reg_class(struct AbiPadding); }
int abi_reg_bitfield(void) { return __builtin_reg_class(struct AbiBitfield); }
int abi_reg_long_double_struct(void) {
  return __builtin_reg_class(struct AbiLongDouble);
}
