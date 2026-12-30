// expected-error: variably modified
int f(int n, int x) {
  switch (x) {
    int a[n];
  case 1:
    return 0;
  }
  return 0;
}
