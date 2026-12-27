int main() {
  {
    extern int leaked;
  }
  return leaked;
}
