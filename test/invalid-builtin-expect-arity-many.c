// expected-error: too many arguments
int f(void) { return __builtin_expect(1, 0, 2); }
