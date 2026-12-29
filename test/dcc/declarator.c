#include "test.h"

// Declarations sharing a base type must keep their own names.
int multi_a = 1, multi_b = 2, multi_c = 3;
typedef int alias_int_a, alias_int_b;
alias_int_a alias_a = 5, alias_b = 6;
alias_int_b alias_c = 7;

struct Pair {
  int first, second;
};

// Function typedefs and declarations with distinct parameter names.
typedef int pair_fn_a(int x), pair_fn_b(int y);
pair_fn_a multi_fn_a, multi_fn_b;

int multi_fn_a(int a) { return a + 10; }
int multi_fn_b(int b) { return b + 20; }

// Prototype and definition use different parameter names.
int proto_def(int left, int right);
int proto_def(int x, int y) { return x * 10 + y; }

int two_protos(int first, int second), two_protos_b(int third);
int two_protos(int a, int b) { return a - b; }
int two_protos_b(int c) { return c * 2; }

// Parenthesized declarators keep their own parameter names.
int(paren_fn)(int p) { return p + 7; }
int((nested_paren_fn))(int q) { return q + 8; }

int factory_inc(int y) { return y + 1; }
int factory_dec(int y) { return y - 1; }

// The defined function owns x; the returned function's y must not leak.
int (*factory(int x))(int y) {
  if (x > 0)
    return factory_inc;
  return factory_dec;
}

// Array and callback parameters keep their declarator names, including
// when the prototype and definition name them differently.
int array_param(int values[4], int n) {
  int sum = 0;
  for (int i = 0; i < n; i++)
    sum = sum + values[i];
  return sum;
}

int callback_param(int (*cb)(int arg), int v, int mixed[3]);
int callback_param(int (*fn)(int y), int value, int arr[3]) {
  return fn(value) + arr[0];
}

int local_multi(void) {
  int a = 3, b = 4, c = a + b;
  alias_int_a x = c, y = a;
  alias_int_b z = 2;
  return x * 100 + y * 10 + b + z;
}

// Omitted names in function type parameters are function type suffixes.
typedef int decl_arg_t;
typedef int decl_fn_t(int);
typedef int ellipsis_fn_t(...);

int zero_arg_fn(void) { return 7; }

int f1(int (), int);
int f1(int (*fn)(), int y) { return fn() + y; }

int f2(int (int x), int);
int f2(int (*fn)(int), int y) { return fn(y); }

int f3(int (int), int);
int f3(int (*fn)(int), int y) { return fn(y) * 2; }

int f4(int (*[4])(int), int);
int f4(int (**fns)(int), int y) { return fns[0](y) + fns[1](y); }

int f5(int (int()), int (*)());
int apply_zero(int (*cb)()) { return cb() + 1; }
int f5(int (*fn)(int (*)()), int (*cb)()) { return fn(cb); }

int f6(int (decl_arg_t), int);
int f6(int (*fn)(decl_arg_t), int y) { return fn(y) + 100; }

int paren_param(int (value), int add) { return value + add; }
int (paren_var) = 17;

int main() {
  ASSERT(1, multi_a);
  ASSERT(2, multi_b);
  ASSERT(3, multi_c);
  ASSERT(5, alias_a);
  ASSERT(6, alias_b);
  ASSERT(7, alias_c);

  struct Pair pair = {8, 9};
  ASSERT(89, pair.first * 10 + pair.second);

  ASSERT(11, multi_fn_a(1));
  ASSERT(24, multi_fn_b(4));
  ASSERT(34, proto_def(3, 4));
  ASSERT(2, two_protos(7, 5));
  ASSERT(12, two_protos_b(6));
  ASSERT(9, paren_fn(2));
  ASSERT(10, nested_paren_fn(2));

  int (*fp)(int) = factory(1);
  ASSERT(6, fp(5));
  fp = factory(-1);
  ASSERT(4, fp(5));

  int values[4] = {1, 2, 3, 4};
  ASSERT(10, array_param(values, 4));

  int mixed[3] = {7, 0, 0};
  ASSERT(19, callback_param(factory_inc, 11, mixed));

  ASSERT(736, local_multi());

  ASSERT(12, f1(zero_arg_fn, 5));
  ASSERT(11, f2(factory_inc, 10));
  ASSERT(22, f3(factory_inc, 10));
  int (*fns[4])(int) = {factory_inc, factory_dec, factory_inc,
                        factory_dec};
  ASSERT(20, f4(fns, 10));
  ASSERT(8, f5(apply_zero, zero_arg_fn));
  ASSERT(113, f6(factory_inc, 12));
  ASSERT(13, paren_param(9, 4));
  ASSERT(17, paren_var);

  ASSERT(1, __builtin_types_compatible_p(int (int), decl_fn_t));
  ASSERT(1, __builtin_types_compatible_p(int (decl_arg_t), decl_fn_t));
  ASSERT(1, __builtin_types_compatible_p(int (), int (void)));
  ASSERT(1, __builtin_types_compatible_p(int (...), ellipsis_fn_t));
  ASSERT(0, __builtin_types_compatible_p(int (int), int (*)(int)));

  printf("ok\n");
}
