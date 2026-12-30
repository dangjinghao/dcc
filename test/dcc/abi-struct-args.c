#include "test.h"

struct GP2 {
  long a;
  long b;
};

struct SSE2 {
  double a;
  double b;
};

struct MixedDI {
  double d;
  long l;
};

struct MixedID {
  long l;
  double d;
};

struct __attribute__((packed)) Packed {
  char c;
  int i;
};

struct LD {
  long double ld;
};

struct SmallReg {
  int x;
  int y;
};

struct Big {
  long a;
  long b;
  long c;
};

static int gp_pair_spill(long a, long b, long c, long d, long e,
                         struct GP2 p, long tail) {
  return (int)(a + b + c + d + e + p.a + p.b + tail);
}

static int sse_pair_spill(double a, double b, double c, double d, double e,
                          double f, double g, struct SSE2 p, double tail) {
  return (int)(a + b + c + d + e + f + g + p.a + p.b + tail);
}

static int mixed_gp_di(long a, long b, long c, long d, long e, long f,
                       struct MixedDI m, double tail) {
  return (int)(a + b + c + d + e + f + m.d + m.l + tail);
}

static int mixed_gp_id(long a, long b, long c, long d, long e, long f,
                       struct MixedID m, double tail) {
  return (int)(a + b + c + d + e + f + m.l + m.d + tail);
}

static int mixed_sse_di(double a, double b, double c, double d, double e,
                        double f, double g, double h, struct MixedDI m,
                        long tail) {
  return (int)(a + b + c + d + e + f + g + h + m.d + m.l + tail);
}

static int mixed_sse_id(double a, double b, double c, double d, double e,
                        double f, double g, double h, struct MixedID m,
                        long tail) {
  return (int)(a + b + c + d + e + f + g + h + m.l + m.d + tail);
}

static int packed_mix(int a, struct Packed p, int b) {
  return a + p.c + p.i + b;
}

static int ld_mix(long a, struct LD s, long double extra, long b) {
  if (((long)&s & 15) != 0)
    return -1;
  if (s.ld != 2.5L || extra != 3.5L)
    return -2;
  return (int)(a + b + (long)s.ld + (long)extra);
}

static struct Big make_big(long a, long b, long c, long d, struct GP2 p,
                           long tail) {
  struct Big r;
  r.a = a + p.a;
  r.b = b + c + p.b;
  r.c = d + tail;
  return r;
}

static int mutate_small(struct SmallReg s) {
  int v = s.x * 10 + s.y;
  s.x = 70;
  s.y = 80;
  return v;
}

static int mutate_packed(struct Packed p) {
  int v = p.c * 100 + p.i;
  p.c = 9;
  p.i = 9999;
  return v;
}

static long mutate_big(struct Big b) {
  long v = b.a;
  b.a = 50;
  b.b = 60;
  b.c = 70;
  return v;
}

typedef int (*pair_fn)(long, long, long, long, long, struct GP2, long);

int main(void) {
  struct GP2 gp = {10, 20};
  ASSERT(52, gp_pair_spill(1, 2, 3, 4, 5, gp, 7));

  struct SSE2 sp = {10.0, 20.0};
  ASSERT(66, sse_pair_spill(1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, sp, 8.0));

  struct MixedDI mdi = {7.0, 8};
  struct MixedID mid = {8, 7.0};
  ASSERT(45, mixed_gp_di(1, 2, 3, 4, 5, 6, mdi, 9.0));
  ASSERT(45, mixed_gp_id(1, 2, 3, 4, 5, 6, mid, 9.0));
  ASSERT(62, mixed_sse_di(1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, mdi, 11));
  ASSERT(62, mixed_sse_id(1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, mid, 11));

  ASSERT(5, sizeof(struct Packed));
  struct Packed packed = {3, 1000};
  ASSERT(1009, packed_mix(2, packed, 4));
  ASSERT(1300, mutate_packed(packed));
  ASSERT(3, packed.c);
  ASSERT(1000, packed.i);

  struct LD ld = {2.5L};
  ASSERT(14, ld_mix(4, ld, 3.5L, 5));

  struct Big big = make_big(1, 2, 3, 4, gp, 5);
  ASSERT(11, big.a);
  ASSERT(25, big.b);
  ASSERT(9, big.c);
  ASSERT(11, mutate_big(big));
  ASSERT(11, big.a);
  ASSERT(25, big.b);
  ASSERT(9, big.c);

  struct SmallReg sr = {1, 2};
  ASSERT(12, mutate_small(sr));
  ASSERT(1, sr.x);
  ASSERT(2, sr.y);

  pair_fn fp = gp_pair_spill;
  ASSERT(52, fp(1, 2, 3, 4, 5, gp, 7));

  printf("OK\n");
  return 0;
}
