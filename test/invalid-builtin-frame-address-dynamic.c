// expected-error: integer constant expression
void *f(int level) { return __builtin_frame_address(level); }
