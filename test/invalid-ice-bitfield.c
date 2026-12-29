// expected-error: not a compile-time constant
struct S {
  int x : 1 / 0;
};
