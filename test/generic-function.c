// expected-error: generic association type must be a complete object type
int f(void) { return _Generic(0, int (void): 1, default: 0); }
