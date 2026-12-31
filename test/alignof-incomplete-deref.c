// expected-error: invalid application of '_Alignof' to incomplete type
struct A;
struct A *p;
int x = _Alignof *p;
