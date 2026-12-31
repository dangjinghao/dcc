// expected-error: thread-local declaration conflicts with a same name non-thread-local declaration
_Thread_local int x;
int x;
