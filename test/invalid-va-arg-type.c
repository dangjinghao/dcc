// expected-error: va_arg type must be a complete object type
struct S;
int f(void *ap) { return __builtin_va_arg(ap, struct S); }
