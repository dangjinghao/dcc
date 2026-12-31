// expected-error: _Thread_local at block scope requires static or extern
void f(void) { _Thread_local int x; }
