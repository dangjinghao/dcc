// expected-error: invalid pointer arithmetic: incomplete pointer type
enum E;
int f(enum E *p) {
  return (int)(p + 1);
}
