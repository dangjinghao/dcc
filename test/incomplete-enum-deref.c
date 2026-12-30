// expected-error: incomplete enum type
enum E;
int f(enum E *p) {
  return *p;
}
