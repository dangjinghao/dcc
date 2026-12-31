// expected-error: _Thread_local is not allowed on a struct or union member
struct S { _Thread_local int x; };
