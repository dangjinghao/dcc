// expected-error: redeclared as a different kind of symbol
int main(void) {
  int x = 0;
  enum { x };
  return x;
}
