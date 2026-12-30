// expected-error: not a compile-time constant
struct S { int x; };
struct S src = (struct S){1};
struct S dst = src;
