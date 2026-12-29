// expected-error: incompatible pointer
long f(int *p, long *q) { return p - q; }
