// expected-error: width of bit-field exceeds its type
struct S {
  _Bool x : 2;
};
