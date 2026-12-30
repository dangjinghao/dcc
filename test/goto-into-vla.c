// expected-error: variably modified
int f(int n) {
  goto L;
  int a[n];
L:
  return 0;
}
