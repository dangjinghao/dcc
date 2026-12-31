// expected-error: invalid application of 'sizeof' to incomplete type
extern int x[];
int y = sizeof x;
