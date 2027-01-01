// expected-error: bit-field has invalid type
struct S {
  _Atomic int x : 3;
};
