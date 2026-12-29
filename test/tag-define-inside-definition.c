// expected-error: redefinition of struct S
struct S {
  struct S {
    int x;
  } inner;
};
