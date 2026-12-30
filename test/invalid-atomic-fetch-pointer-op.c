// expected-error: invalid atomic fetch operand type
int f(void) {
  _Atomic(int *) p = 0;
  return __builtin_atomic_fetch_or(&p, 1, 5);
}
