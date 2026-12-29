// expected-error: incompatible assignment
struct A {
  int x;
};

struct B {
  int x;
};

void take(struct A a);
void f(struct B b) { take(b); }
