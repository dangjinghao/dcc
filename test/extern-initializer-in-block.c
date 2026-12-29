// expected-error: initialized and declared 'extern'
int main(void) {
  extern int x = 1;
  return x;
}
