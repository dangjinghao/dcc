// expected-error: bit count of zero is undefined
int x = __builtin_ctz(0x100000000ULL);
