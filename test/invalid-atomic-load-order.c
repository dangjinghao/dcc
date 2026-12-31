// expected-error: invalid memory order
int f(void) {
  _Atomic int x = 0;
  return __builtin_atomic_load(&x, 3);
}
