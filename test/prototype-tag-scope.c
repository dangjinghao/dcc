// expected-error: conflicting types for f
void f(struct S *);
struct S { int x; };
void f(struct S *);
