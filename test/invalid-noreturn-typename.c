// expected-error: '_Noreturn' can only appear on functions
int x = sizeof(_Noreturn void(void));
