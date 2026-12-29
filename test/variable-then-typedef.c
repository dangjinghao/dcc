// expected-error: redeclared as a different kind of symbol
int main(void) {
  int x = 0;
  typedef int x;
  return x;
}
