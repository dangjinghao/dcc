// expected-error: va_arg first argument must be va_list
int f(int *ap) { return __builtin_va_arg(ap, int); }
