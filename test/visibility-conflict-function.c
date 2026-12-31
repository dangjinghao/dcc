// expected-error: conflicting visibility for f
int f(void) __attribute__((visibility("hidden")));
int f(void) __attribute__((visibility("default"))) { return 0; }
