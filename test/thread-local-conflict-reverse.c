// expected-error: thread-local declaration conflicts with a same name non-thread-local declaration
int x;
_Thread_local int x;
