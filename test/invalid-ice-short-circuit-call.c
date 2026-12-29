// expected-error: not a compile-time constant
int f(void);
enum { E = 0 && f() };
