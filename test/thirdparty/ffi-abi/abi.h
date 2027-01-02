#ifndef FFI_ABI_H
#define FFI_ABI_H

struct Mixed {
  int i;
  double d;
};

struct Large {
  long a;
  long b;
  long c;
  long d;
};

typedef long (*closure_fn)(int tag, struct Mixed value, double scale);

struct Mixed mixed_roundtrip(struct Mixed value, long bias);
long mixed_gp_spill(long a, long b, long c, long d, long e, long f,
                    struct Mixed value, double tail);
struct Large make_large(long base, double scale);
double vararg_mix(int pairs, ...);
long call_closure(closure_fn callback, int tag, struct Mixed value,
                  double scale);

#endif
