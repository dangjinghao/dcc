// expected-error: conflicting visibility for b
__attribute__((visibility("hidden"))) int a, b;
int b __attribute__((visibility("default")));
