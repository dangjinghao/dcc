// expected-error: expected type name in generic association
int f(void) { return _Generic(0, : 1); }
