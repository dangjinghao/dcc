// expected-error: must be 0
void *f(void) { return __builtin_frame_address(-1); }
