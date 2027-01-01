// expected-error: invalid application of '_Alignof' to bit-field
struct S {
  int x : 1;
};

int f(struct S s) {
  return __alignof__(s.x);
}
