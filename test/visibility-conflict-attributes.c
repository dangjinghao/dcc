// expected-error: conflicting visibility attributes
__attribute__((visibility("hidden"))) int f(void)
    __attribute__((visibility("default")));
