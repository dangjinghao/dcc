// expected-error: invalid memory order
int f(void) {
  _Atomic int x = 0;
  int old = 0;
  return __builtin_atomic_compare_exchange_strong(&x, &old, 1, 5, 3);
}
