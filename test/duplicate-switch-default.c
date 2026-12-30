// expected-error: multiple default labels in one switch
int f(int n) {
  switch (n) {
  default:
  default:
    return 0;
  }
}
