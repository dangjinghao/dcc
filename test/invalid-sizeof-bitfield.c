// expected-error: invalid application of 'sizeof' to bit-field
struct S {
  int x : 1;
};

int f(struct S s) {
  return sizeof s.x;
}
