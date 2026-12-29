// expected-error: not an lvalue
void f(int i, int j) { (void)&(i, j); }
