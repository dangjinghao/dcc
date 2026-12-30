// expected-error: duplicate case value
int f(unsigned n) {
  switch (n) {
  case -1:
    return 1;
  case 4294967295u:
    return 2;
  }
  return 0;
}
