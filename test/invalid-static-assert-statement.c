// expected-error: _Static_assert is not allowed as a statement
int main(void) {
  if (1)
    _Static_assert(1, "not a statement");
  return 0;
}
