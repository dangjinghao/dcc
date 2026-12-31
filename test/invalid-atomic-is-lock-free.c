// expected-error: pointer to complete atomic type expected
int f(void) {
  int x = 0;
  return __builtin_atomic_is_lock_free(&x);
}
