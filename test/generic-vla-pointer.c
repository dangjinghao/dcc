// expected-error: generic association type may not be variably modified
int f(int n) { return _Generic(0, int (**)[n]: 1, default: 0); }
