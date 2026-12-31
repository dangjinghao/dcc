// expected-error: conflicting visibility for x
int x __attribute__((visibility("hidden")));
extern int x __attribute__((visibility("default")));
