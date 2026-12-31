// expected-error: not a compile-time constant
int value;
_Static_assert(value, "not constant");
