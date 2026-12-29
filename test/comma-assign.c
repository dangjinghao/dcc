// expected-error: not a modifiable lvalue
void f(int i, int j) { (i = 5, j) = 6; }
