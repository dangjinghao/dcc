// expected-error: not a compile-time constant
enum { E = (int)(1.5 + 2.0) };
