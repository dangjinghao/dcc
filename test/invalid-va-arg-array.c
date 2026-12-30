// expected-error: va_arg type must be a complete object type
int f(void *ap) { return __builtin_va_arg(ap, int[2]); }
