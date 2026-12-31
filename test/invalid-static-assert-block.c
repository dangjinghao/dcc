// expected-error: static assertion failed: block failure
int main(void) {
  _Static_assert(1 == 2, "block failure");
  return 0;
}
