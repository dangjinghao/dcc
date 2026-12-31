// expected-error: static assertion failed: struct failure
struct S {
  _Static_assert(sizeof(int) == 8, "struct failure");
  int x;
};
