// expected-error: invalid application of 'sizeof' to incomplete type
struct A;
struct A *p;
int x = sizeof *p;
