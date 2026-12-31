// expected-error: generic association type must be a complete object type
struct S;
int f(void) { return _Generic(0, struct S: 1, default: 0); }
