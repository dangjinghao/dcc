// expected-error: field has incomplete type
struct A {
  struct A x;
};
