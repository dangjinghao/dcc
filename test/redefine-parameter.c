// expected-error: redefinition of x
int f(int x) {
  int x = 0;
  return x;
}
