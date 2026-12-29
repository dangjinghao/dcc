// expected-error: incompatible pointer types in conditional expression
void f(int flag, int *p, double *q) { flag ? p : q; }
