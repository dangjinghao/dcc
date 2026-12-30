// expected-error: incompatible assignment: void value
int f(void) { return __builtin_expect(1, (void)0); }
