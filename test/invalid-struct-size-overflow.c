// expected-error: type is too large
struct S {
  char a[2147483647];
  char b;
};
