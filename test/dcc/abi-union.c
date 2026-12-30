#include "test.h"
#include <stdarg.h>

union IntDouble {
  int i;
  double d;
};

union TwoFloats {
  float a;
  float b;
};

union OverlapFloats {
  struct {
    float x;
    float y;
  } pair;
  float lane[2];
};

union Padded {
  struct {
    char c;
    int i;
  } s;
  unsigned char raw[8];
};

union PtrFirst {
  int *p;
  unsigned char raw[16];
};

struct PtrHolder {
  char tag;
  union PtrFirst u;
  int tail;
};

struct UnionArray {
  union PtrFirst arr[2];
  int tail;
};

struct NestedUnion {
  char tag;
  union Padded u;
  int tail;
};

union Mixed {
  struct {
    long l;
    double d;
  } s;
};

union Big {
  long v[3];
};

union LongDouble {
  long double ld;
};

union LDBytes {
  long double ld;
  unsigned char raw[16];
};

union __attribute__((packed)) PackedUnion {
  char c[5];
  int i;
};

int global_sink;
union Padded g_padded = {.raw = {1, 2, 3, 4, 5, 6, 7, 8}};
union PtrFirst g_ptr = {.p = &global_sink};
union LongDouble g_ld = {3.5L};

static union IntDouble make_int_union(int i) {
  union IntDouble u;
  u.i = i;
  return u;
}

static union IntDouble make_double_union(double d) {
  union IntDouble u;
  u.d = d;
  return u;
}

static int int_union_value(union IntDouble u) { return u.i; }

static double double_union_value(union IntDouble u) { return u.d; }

static union IntDouble echo_int_double(union IntDouble u) { return u; }

static union TwoFloats echo_two_floats(union TwoFloats u) { return u; }

static float read_two_floats(union TwoFloats u) { return u.b; }

static union OverlapFloats echo_overlap(union OverlapFloats u) { return u; }

static union Padded echo_padded(union Padded u) { return u; }

static int sum_padded_raw(union Padded u) {
  int sum = 0;
  for (int i = 0; i < 8; i++)
    sum += u.raw[i] * (i + 1);
  return sum;
}

static int padded_struct_value(union Padded u) {
  return u.s.c * 1000 + u.s.i;
}

static struct NestedUnion echo_nested_union(struct NestedUnion n) {
  return n;
}

static union PtrFirst echo_ptr_union(union PtrFirst u) { return u; }

static int sum_ptr_raw(union PtrFirst u) {
  int sum = 0;
  for (int i = 0; i < 16; i++)
    sum += u.raw[i];
  return sum;
}

static struct PtrHolder echo_ptr_holder(struct PtrHolder h) { return h; }

static int union_array_value(struct UnionArray a) {
  return a.arr[0].raw[0] * 1000 + a.arr[1].raw[15] * 10 + a.tail;
}

static union Mixed make_mixed(long l, double d) {
  union Mixed u;
  u.s.l = l;
  u.s.d = d;
  return u;
}

static int mixed_sum(union Mixed u) { return (int)(u.s.l + u.s.d); }

static union Big make_big(long a, long b, long c) {
  union Big u;
  u.v[0] = a;
  u.v[1] = b;
  u.v[2] = c;
  return u;
}

static long big_sum(union Big u) { return u.v[0] + u.v[1] + u.v[2]; }

static union LongDouble make_ld_union(long double v) {
  union LongDouble u;
  u.ld = v;
  return u;
}

static long double get_ld_union(union LongDouble u) { return u.ld; }

static long double ld_union_mix(long a, union LongDouble u, long double extra,
                                long b) {
  if (((long)&u & 15) != 0)
    return -1.0L;
  return u.ld + extra + a + b;
}

static union LDBytes echo_ld_bytes(union LDBytes u) { return u; }

static int sum_ld_bytes(union LDBytes u) {
  int sum = 0;
  for (int i = 0; i < 16; i++)
    sum += u.raw[i];
  return sum;
}

static int gp_union_arg_spill(long a, long b, long c, long d, long e, long f,
                              union IntDouble u, long tail) {
  return (int)(a + b + c + d + e + f + u.i + tail);
}

static int sse_union_arg_spill(double a, double b, double c, double d,
                               double e, double f, double g, double h,
                               union TwoFloats u, double tail) {
  return (int)(a + b + c + d + e + f + g + h + u.a + tail);
}

static union IntDouble add_union_int(union IntDouble u, int n) {
  u.i += n;
  return u;
}

typedef union IntDouble (*union_fn)(union IntDouble, int);
typedef union IntDouble (*echo_union_fn)(union IntDouble);

static void check_va_unions(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  union IntDouble id = va_arg(ap, union IntDouble);
  union TwoFloats tf = va_arg(ap, union TwoFloats);
  union Mixed mixed = va_arg(ap, union Mixed);
  union LongDouble ld = va_arg(ap, union LongDouble);
  union Big big = va_arg(ap, union Big);
  long tail = va_arg(ap, long);
  va_end(ap);

  ASSERT(1, id.d == 6.25);
  ASSERT(1, tf.a == 1.25f);
  ASSERT(7, mixed.s.l);
  ASSERT(1, mixed.s.d == 0.5);
  ASSERT(1, ld.ld == 5.5L);
  ASSERT(6, big.v[0]);
  ASSERT(8, big.v[2]);
  ASSERT(9, tail);
}

static void check_va_gp_spill(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  for (int i = 1; i <= 5; i++)
    ASSERT(i, va_arg(ap, int));
  union IntDouble u = va_arg(ap, union IntDouble);
  int tail = va_arg(ap, int);
  va_end(ap);
  ASSERT(1, u.d == 6.5);
  ASSERT(7, tail);
}

static void check_va_sse_spill(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  for (int i = 1; i <= 8; i++)
    ASSERT(1, va_arg(ap, double) == i);
  union TwoFloats u = va_arg(ap, union TwoFloats);
  double tail = va_arg(ap, double);
  va_end(ap);
  ASSERT(1, u.a == 9.5f);
  ASSERT(1, tail == 10.5);
}

int main(void) {
  ASSERT(8, sizeof(union IntDouble));
  ASSERT(8, _Alignof(union IntDouble));
  ASSERT(4, sizeof(union TwoFloats));
  ASSERT(8, sizeof(union Padded));
  ASSERT(16, sizeof(union PtrFirst));
  ASSERT(8, _Alignof(union PtrFirst));
  ASSERT(32, sizeof(struct PtrHolder));
  ASSERT(40, sizeof(struct UnionArray));
  ASSERT(16, sizeof(struct NestedUnion));
  ASSERT(16, sizeof(union LDBytes));
  ASSERT(16, _Alignof(union LDBytes));
  ASSERT(5, sizeof(union PackedUnion));
  ASSERT(1, _Alignof(union PackedUnion));

  union IntDouble iu = make_int_union(42);
  ASSERT(42, int_union_value(iu));
  ASSERT(42, echo_int_double(iu).i);
  union IntDouble du = make_double_union(6.25);
  ASSERT(1, double_union_value(du) == 6.25);
  ASSERT(1, echo_int_double(du).d == 6.25);

  union TwoFloats tf;
  tf.a = 1.25f;
  ASSERT(1, echo_two_floats(tf).a == 1.25f);
  ASSERT(1, read_two_floats(tf) == 1.25f);

  union OverlapFloats ov;
  ov.lane[0] = 1.5f;
  ov.lane[1] = -2.25f;
  union OverlapFloats ov2 = echo_overlap(ov);
  ASSERT(1, ov2.pair.x == 1.5f);
  ASSERT(1, ov2.pair.y == -2.25f);

  ASSERT(204, sum_padded_raw(g_padded));
  union Padded pd;
  for (int i = 0; i < 8; i++)
    pd.raw[i] = (unsigned char)(0x10 + i);
  union Padded pdr = echo_padded(pd);
  ASSERT(0x10, pdr.raw[0]);
  ASSERT(0x13, pdr.raw[3]);
  ASSERT(0x17, pdr.raw[7]);
  pd.s.c = 3;
  pd.s.i = 0x123456;
  ASSERT(0x123456 + 3 * 1000, padded_struct_value(echo_padded(pd)));

  struct NestedUnion nu;
  nu.tag = 'N';
  for (int i = 0; i < 8; i++)
    nu.u.raw[i] = (unsigned char)(i + 1);
  nu.tail = 77;
  struct NestedUnion nur = echo_nested_union(nu);
  ASSERT('N', nur.tag);
  ASSERT(1, nur.u.raw[0]);
  ASSERT(8, nur.u.raw[7]);
  ASSERT(77, nur.tail);

  ASSERT(1, g_ptr.p == &global_sink);
  union PtrFirst pu;
  pu.p = &global_sink;
  ASSERT(1, echo_ptr_union(pu).p == &global_sink);
  for (int i = 0; i < 16; i++)
    pu.raw[i] = (unsigned char)i;
  ASSERT(120, sum_ptr_raw(echo_ptr_union(pu)));

  struct PtrHolder ph;
  ph.tag = 'P';
  ASSERT(8, (int)((char *)&ph.u - (char *)&ph));
  ASSERT(24, (int)((char *)&ph.tail - (char *)&ph));
  for (int i = 0; i < 16; i++)
    ph.u.raw[i] = (unsigned char)(i + 1);
  ph.tail = 5;
  struct PtrHolder phr = echo_ptr_holder(ph);
  ASSERT('P', phr.tag);
  ASSERT(1, phr.u.raw[0]);
  ASSERT(16, phr.u.raw[15]);
  ASSERT(5, phr.tail);

  struct UnionArray ua;
  for (int i = 0; i < 16; i++) {
    ua.arr[0].raw[i] = 0;
    ua.arr[1].raw[i] = 0;
  }
  ua.arr[0].raw[0] = 1;
  ua.arr[1].raw[15] = 2;
  ua.tail = 3;
  ASSERT(1023, union_array_value(ua));

  union Mixed mx = make_mixed(7, 0.5);
  ASSERT(7, (int)mx.s.l);
  ASSERT(1, mx.s.d == 0.5);
  ASSERT(7, mixed_sum(mx));

  union Big big = make_big(10, 20, 30);
  ASSERT(10, big.v[0]);
  ASSERT(30, big.v[2]);
  ASSERT(60, big_sum(big));

  ASSERT(1, get_ld_union(make_ld_union(3.25L)) == 3.25L);
  ASSERT(1, g_ld.ld == 3.5L);
  ASSERT(1, ld_union_mix(1, make_ld_union(2.5L), 3.5L, 4) == 11.0L);
  union LDBytes lb;
  for (int i = 0; i < 16; i++)
    lb.raw[i] = (unsigned char)(i + 1);
  ASSERT(136, sum_ld_bytes(echo_ld_bytes(lb)));
  lb.ld = 4.5L;
  ASSERT(1, echo_ld_bytes(lb).ld == 4.5L);

  union IntDouble spill_u;
  spill_u.i = 7;
  ASSERT(36, gp_union_arg_spill(1, 2, 3, 4, 5, 6, spill_u, 8));
  union TwoFloats spill_f;
  spill_f.a = 9.0f;
  ASSERT(55, sse_union_arg_spill(1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0,
                                 spill_f, 10.0));

  union_fn fp = add_union_int;
  ASSERT(47, fp(make_int_union(42), 5).i);
  echo_union_fn efp = echo_int_double;
  ASSERT(1, efp(make_double_union(8.75)).d == 8.75);

  check_va_unions(0, du, tf, mx, make_ld_union(5.5L), make_big(6, 7, 8), 9L);
  union IntDouble va_gp_u;
  va_gp_u.d = 6.5;
  check_va_gp_spill(0, 1, 2, 3, 4, 5, va_gp_u, 7);
  union TwoFloats va_sse_u;
  va_sse_u.a = 9.5f;
  check_va_sse_spill(0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, va_sse_u,
                     10.5);

  printf("OK\n");
  return 0;
}
