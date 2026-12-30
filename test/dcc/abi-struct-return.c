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

struct Inner {
  short x;
  short y;
};

struct Nested {
  struct Inner in;
  int n;
  double d;
};

struct LD {
  long double ld;
};

struct Big {
  long a;
  long b;
  long c;
};

static struct GP2 make_gp(long a, long b) {
  struct GP2 r;
  r.a = a;
  r.b = b;
  return r;
}

static struct SSE2 make_sse(double a, double b) {
  struct SSE2 r;
  r.a = a;
  r.b = b;
  return r;
}

static struct MixedDI make_di(double d, long l) {
  struct MixedDI r;
  r.d = d;
  r.l = l;
  return r;
}

static struct MixedID make_id(long l, double d) {
  struct MixedID r;
  r.l = l;
  r.d = d;
  return r;
}

static struct MixedDI make_di_args(long a, double b, int c) {
  struct MixedDI r;
  r.d = b + c;
  r.l = a + c;
  return r;
}

static struct MixedID make_id_args(double a, long b, int c) {
  struct MixedID r;
  r.l = b + c;
  r.d = a + c;
  return r;
}

static struct Packed make_packed(char c, int i) {
  struct Packed r;
  r.c = c;
  r.i = i;
  return r;
}

static struct Packed packed_pressure(long a, struct Packed p, long b, long c,
                                     long d, long e, long f, long g) {
  struct Packed r;
  r.c = p.c + (char)(a + b + c);
  r.i = p.i + (int)(d + e + f + g);
  return r;
}

static int sum_packed(struct Packed p) { return p.c * 10 + p.i; }

static struct Nested make_nested(short x, short y, int n, double d) {
  struct Nested r;
  r.in.x = x;
  r.in.y = y;
  r.n = n;
  r.d = d;
  return r;
}

static struct LD make_ld(long a, long double v, long b) {
  struct LD r;
  r.ld = v + (long double)(a + b);
  return r;
}

static long double ld_value(struct LD s) { return s.ld; }

static struct Big make_big(long a, long b, long c) {
  struct Big r;
  r.a = a;
  r.b = b;
  r.c = c;
  return r;
}

static long sum_big(struct Big b) { return b.a + b.b + b.c; }

static struct Big make_big_pressure(long a, long b, long c, long d, long e,
                                    long f, long g) {
  struct Big r;
  r.a = a + b;
  r.b = c + d;
  r.c = e + f + g;
  return r;
}

static struct Big make_big_with_gp2(long a, long b, long c, long d,
                                    struct GP2 p, long e) {
  struct Big r;
  r.a = a + p.a;
  r.b = b + p.b;
  r.c = c + d + e;
  return r;
}

typedef struct GP2 (*gp_fn)(long, long);
typedef struct Packed (*packed_fn)(char, int);
typedef struct LD (*ld_fn)(long, long double, long);
typedef struct Big (*big_fn)(long, long, long);

int main(void) {
  ASSERT(5, sizeof(struct Packed));
  ASSERT(16, sizeof(struct Nested));
  ASSERT(16, sizeof(struct LD));
  ASSERT(24, sizeof(struct Big));

  struct GP2 gp = make_gp(10, 20);
  ASSERT(10, gp.a);
  ASSERT(20, gp.b);
  ASSERT(30, make_gp(30, 40).a);
  ASSERT(40, make_gp(30, 40).b);

  struct SSE2 sp = make_sse(1.25, 2.5);
  ASSERT(1, sp.a == 1.25);
  ASSERT(1, sp.b == 2.5);
  ASSERT(1, make_sse(3.5, 4.75).b == 4.75);

  struct MixedDI di = make_di(1.25, 7);
  ASSERT(1, di.d == 1.25);
  ASSERT(7, di.l);
  struct MixedID id = make_id(8, 2.5);
  ASSERT(8, id.l);
  ASSERT(1, id.d == 2.5);
  ASSERT(1, make_di(3.5, 9).d == 3.5);
  ASSERT(9, make_di(3.5, 9).l);
  ASSERT(10, make_id(10, 4.5).l);
  ASSERT(1, make_id(10, 4.5).d == 4.5);

  struct MixedDI di2 = make_di_args(10, 2.5, 3);
  ASSERT(1, di2.d == 5.5);
  ASSERT(13, di2.l);
  struct MixedID id2 = make_id_args(1.5, 20, 2);
  ASSERT(22, id2.l);
  ASSERT(1, id2.d == 3.5);

  struct Packed pk = make_packed(3, 1000);
  ASSERT(3, pk.c);
  ASSERT(1000, pk.i);
  ASSERT(4, make_packed(4, 2000).c);
  ASSERT(2000, make_packed(4, 2000).i);
  ASSERT(1030, sum_packed(make_packed(3, 1000)));
  struct Packed pp = packed_pressure(1, pk, 2, 3, 4, 5, 6, 7);
  ASSERT(9, pp.c);
  ASSERT(1022, pp.i);

  struct Nested ns = make_nested(12, 13, 42, 2.5);
  ASSERT(12, ns.in.x);
  ASSERT(13, ns.in.y);
  ASSERT(42, ns.n);
  ASSERT(1, ns.d == 2.5);
  ASSERT(99, make_nested(1, 2, 99, 3.0).n);
  ASSERT(1, make_nested(1, 2, 99, 3.0).d == 3.0);
  ASSERT(2, make_nested(1, 2, 99, 3.0).in.y);

  struct LD ld = make_ld(2, 1.5L, 3);
  ASSERT(1, ld.ld == 6.5L);
  ASSERT(6, (int)make_ld(2, 1.5L, 3).ld);
  ASSERT(1, ld_value(make_ld(2, 1.5L, 3)) == 6.5L);

  struct Big big = make_big(1, 2, 3);
  ASSERT(1, big.a);
  ASSERT(2, big.b);
  ASSERT(3, big.c);
  ASSERT(6, make_big(4, 5, 6).c);
  ASSERT(6, sum_big(make_big(1, 2, 3)));
  big = make_big(7, 8, 9);
  ASSERT(7, big.a);
  ASSERT(8, big.b);
  ASSERT(9, big.c);

  struct Big bp = make_big_pressure(1, 2, 3, 4, 5, 6, 7);
  ASSERT(3, bp.a);
  ASSERT(7, bp.b);
  ASSERT(18, bp.c);
  struct Big bg = make_big_with_gp2(1, 2, 3, 4, gp, 5);
  ASSERT(11, bg.a);
  ASSERT(22, bg.b);
  ASSERT(12, bg.c);

  gp_fn gpf = make_gp;
  struct GP2 gpf_res = gpf(50, 60);
  ASSERT(50, gpf_res.a);
  ASSERT(60, gpf_res.b);
  packed_fn pf = make_packed;
  struct Packed pk2 = pf(5, 3000);
  ASSERT(5, pk2.c);
  ASSERT(3000, pk2.i);
  ASSERT(4000, pf(6, 4000).i);
  ld_fn ldf = make_ld;
  struct LD ld2 = ldf(4, 2.5L, 5);
  ASSERT(1, ld2.ld == 11.5L);
  big_fn bf = make_big;
  struct Big bf_res = bf(11, 12, 13);
  ASSERT(11, bf_res.a);
  ASSERT(12, bf_res.b);
  ASSERT(13, bf_res.c);

  printf("OK\n");
  return 0;
}
