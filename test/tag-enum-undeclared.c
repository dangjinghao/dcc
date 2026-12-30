// expected-error: variable has incomplete type
enum Missing;
int main(void) {
  enum Missing value;
  return 0;
}
