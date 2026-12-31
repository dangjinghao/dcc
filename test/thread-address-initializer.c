// expected-error: not a compile-time constant
_Thread_local int x;
int *p = &x;
