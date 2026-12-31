// expected-error: duplicate default in generic selection
int f(void) { return _Generic(0, default: 1, int: 2, default: 3); }
