// expected-error: redeclared as a different kind of symbol
int main(void) {
  enum { x };
  int x = 0;
  return x;
}
