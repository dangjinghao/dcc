// expected-error: static and extern may not be used together
void f(void) { extern static _Thread_local int x; }
