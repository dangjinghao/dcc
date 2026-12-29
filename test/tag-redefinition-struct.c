// expected-error: redefinition of struct S
struct S {
  int a;
};
struct S {
  int b;
};
