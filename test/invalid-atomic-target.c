// expected-error: pointer to atomic object expected
int f(void) {
  int x = 0;
  return __builtin_atomic_load(&x, 0);
}
