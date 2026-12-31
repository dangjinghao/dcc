// expected-error: not a compile-time constant
int f(void) {
  static int self = self;
  return self;
}
