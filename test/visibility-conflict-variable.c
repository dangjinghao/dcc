// expected-error: conflicting visibility for x
extern int x __attribute__((visibility("default")));
extern int x __attribute__((visibility("hidden")));
