// expected-error: incomplete enum type
enum E;
int f(enum E value) {
  return 0;
}
