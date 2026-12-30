#include "test.h"

struct Elem {
  float x;
};

struct NS {
  struct Elem a[4];
};

struct __attribute__((aligned(16))) Pad {
  int x;
};

struct __attribute__((aligned(16))) FPad {
  float x;
};

struct Gap {
  char c;
  int i;
};

struct Trail {
  int i;
  char c;
};

static int ns_sum(struct NS ns) {
  return (int)ns.a[0].x + (int)ns.a[1].x + (int)ns.a[2].x +
         (int)ns.a[3].x;
}

static int combine1(struct NS ns, struct Pad pad, struct FPad fp, double d) {
  return ns_sum(ns) + pad.x + (int)fp.x + (int)d;
}

static int combine2(double d, struct FPad fp, struct Pad pad, struct NS ns) {
  return ns_sum(ns) + pad.x + (int)fp.x + (int)d;
}

static int check_pad(struct Pad p) {
  if (((long)&p & 15) != 0)
    return -1;
  return p.x;
}

static int check_fpad(struct FPad p) {
  if (((long)&p & 15) != 0)
    return -1;
  return (int)p.x;
}

static struct Pad make_pad(int x) {
  struct Pad p;
  p.x = x;
  return p;
}

static struct FPad make_fpad(float x) {
  struct FPad p;
  p.x = x;
  return p;
}

static struct Gap make_gap(int c, int i) {
  struct Gap g;
  g.c = (char)c;
  g.i = i;
  return g;
}

static struct Trail make_trail(int i, int c) {
  struct Trail t;
  t.i = i;
  t.c = (char)c;
  return t;
}

static int read_gap(struct Gap g) {
  if (g.c != 3)
    return -1;
  return g.i;
}

static int read_trail(struct Trail t) {
  if (t.c != 5)
    return -1;
  return t.i;
}

static int gap_mix1(struct Gap g, struct Trail t, int n) {
  return g.c + g.i + t.c + t.i + n;
}

static int gap_mix2(int n, struct Trail t, struct Gap g) {
  return g.c + g.i + t.c + t.i + n;
}

int main(void) {
  struct NS ns;
  ns.a[0].x = 1.0f;
  ns.a[1].x = 2.0f;
  ns.a[2].x = 3.0f;
  ns.a[3].x = 4.0f;
  struct Pad pad;
  pad.x = 6;
  struct FPad fpad;
  fpad.x = 4.0f;

  ASSERT(10, ns_sum(ns));
  ASSERT(27, combine1(ns, pad, fpad, 7.0));
  ASSERT(27, combine2(7.0, fpad, pad, ns));

  ASSERT(6, check_pad(pad));
  ASSERT(4, check_fpad(fpad));
  struct Pad lp;
  lp.x = 13;
  ASSERT(0, (int)((long)&lp & 15));
  struct FPad lfp;
  lfp.x = 8.0f;
  ASSERT(0, (int)((long)&lfp & 15));
  ASSERT(8, check_fpad(lfp));

  struct Pad rp;
  rp = make_pad(17);
  ASSERT(17, check_pad(rp));
  ASSERT(0, (int)((long)&rp & 15));
  struct FPad rfp;
  rfp = make_fpad(9.0f);
  ASSERT(9, check_fpad(rfp));
  ASSERT(0, (int)((long)&rfp & 15));

  ASSERT(0x123456, read_gap(make_gap(3, 0x123456)));
  ASSERT(0x234567, read_trail(make_trail(0x234567, 5)));
  ASSERT(0x123456 + 0x234567 + 10,
         gap_mix1(make_gap(3, 0x123456), make_trail(0x234567, 5), 2));
  ASSERT(0x123456 + 0x234567 + 10,
         gap_mix2(2, make_trail(0x234567, 5), make_gap(3, 0x123456)));

  printf("OK\n");
  return 0;
}
