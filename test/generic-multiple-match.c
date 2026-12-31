// expected-error: controlling expression type is compatible with multiple generic association types
int f(void) {
  int (*fp)();
  return _Generic(fp, int (*)(int): 1, int (*)(long): 2, default: 0);
}
