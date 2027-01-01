// expected-error: too many arguments
void *f(void) { return __builtin_frame_address(0, 1); }
