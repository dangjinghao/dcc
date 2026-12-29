// expected-error: not allowed in a function definition
int f(int (*p)[*]) { return 0; }
