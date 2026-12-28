struct S {
  const int x;
};

void f(struct S *p) { p->x = 1; }
