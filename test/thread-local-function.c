// expected-error: _Thread_local may not be used on a function
_Thread_local int f(void) { return 0; }
