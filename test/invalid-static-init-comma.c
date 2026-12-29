// expected-error: not a compile-time constant
int f(void) { return 1; }
int x = (f(), 1);
