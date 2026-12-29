// expected-error: tentative definition of s has incomplete type
struct S;
extern struct S s;
struct S s;
