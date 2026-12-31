// expected-error: invalid memory order
void f(void) {
  _Atomic int x = 0;
  __builtin_atomic_store(&x, 1, 2);
}
