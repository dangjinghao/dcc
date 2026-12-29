// expected-error: incompatible assignment
struct A {
  int x;
};

struct B {
  int x;
};

struct A f(struct B b) { return b; }
