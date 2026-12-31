// expected-error: visibility attribute requires a string literal
int f(void) __attribute__((visibility(hidden)));
