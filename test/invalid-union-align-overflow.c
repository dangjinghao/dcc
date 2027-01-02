// expected-error: type is too large
union U {
  char a[2147483647];
} __attribute__((aligned(2)));
