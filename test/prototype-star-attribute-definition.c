// expected-error: not allowed in a function definition
void f(int a[*] __attribute__((noinline))) {}
