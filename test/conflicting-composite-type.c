// expected-error: conflicting types for a
extern int (*a)[];
extern int (*a)[2];
extern int (*a)[3];
