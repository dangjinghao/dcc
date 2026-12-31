// expected-error: invalid application of 'sizeof' to incomplete type
struct A;
int x = sizeof(struct A);
struct A { int x; };
