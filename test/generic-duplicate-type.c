// expected-error: duplicate compatible generic association type
typedef int T;
int f(void) { return _Generic((char)0, int: 1, T: 2); }
