// expected-error: '_Noreturn' can only appear on functions
struct S {
  _Noreturn void f(void);
};
