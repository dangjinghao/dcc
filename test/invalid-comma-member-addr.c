// expected-error: not an lvalue
struct S {
  int i;
};
void f(int i, struct S s) { (void)sizeof(&(i, s).i); }
