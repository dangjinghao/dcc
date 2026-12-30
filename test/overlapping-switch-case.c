// expected-error: overlapping case range
int f(int n) {
  switch (n) {
  case 1 ... 5:
    return 1;
  case 4 ... 8:
    return 2;
  }
  return 0;
}
