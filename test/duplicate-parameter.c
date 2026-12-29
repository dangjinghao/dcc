// expected-error: redefinition of x
int f(int x, int x) {
  return x;
}
