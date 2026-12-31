// expected-error: static and extern may not be used together
void f(void) { static extern _Thread_local int x; }
