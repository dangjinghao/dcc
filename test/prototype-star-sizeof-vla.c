// expected-error: requires a runtime size
void f(int a[sizeof(int [*])]);
