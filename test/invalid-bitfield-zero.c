// expected-error: zero width for bit-field
struct S {
  int x : 0;
};
