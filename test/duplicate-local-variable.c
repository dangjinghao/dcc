// expected-error: redefinition of a
int main(void) {
  int a[3];
  _Atomic int *a = 0;
  return 0;
}
