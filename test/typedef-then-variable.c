// expected-error: redeclared as a different kind of symbol
int main(void) {
  typedef int x;
  x x = 0;
  return x;
}
