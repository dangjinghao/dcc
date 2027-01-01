// expected-error: bit count of zero is undefined
enum { X = __builtin_clz(0) };
