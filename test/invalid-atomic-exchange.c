// expected-error: pointer expected
int f(void) { return __builtin_atomic_exchange(42, 1); }
