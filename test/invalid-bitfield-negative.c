// expected-error: negative width in bit-field
struct S {
  int x : -1;
};
