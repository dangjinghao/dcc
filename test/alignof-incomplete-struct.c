// expected-error: invalid application of '_Alignof' to incomplete type
struct A;
int x = _Alignof(struct A);
