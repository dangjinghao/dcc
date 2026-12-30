// expected-error: va_arg first argument must be va_list
struct S {
  int x;
};

int f(struct S *ap) { return __builtin_va_arg(ap, int); }
