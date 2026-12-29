// expected-error: undefined variable
int main() {
  {
    extern int leaked;
  }
  return leaked;
}
