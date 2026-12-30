// expected-error: invalid atomic fetch operand type
int f(void) {
  _Atomic _Bool x = 0;
  return __builtin_atomic_fetch_add(&x, 1, 5);
}
