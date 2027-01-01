// expected-error: width of bit-field exceeds its type
struct S {
  int x : 33;
};
