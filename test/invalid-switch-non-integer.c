// expected-error: switch quantity not an integer
int f(int *p) {
  switch (p) {
  default:
    return 0;
  }
}
