// expected-error: not a compile-time constant
int f(int x) {
  static int y = x;
  return y;
}
