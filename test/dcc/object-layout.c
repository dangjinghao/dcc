#include "test.h"

struct __attribute__((aligned(16))) AlignedA {
  int x;
};
struct Nested {
  char c;
  struct AlignedA a;
  int y;
};
struct MemberAligned {
  char c;
  _Alignas(16) int x;
  int y;
};
struct __attribute__((packed)) Packed {
  char c;
  int i;
};
struct PackedNest {
  char c;
  struct Packed p;
  int tail;
};
struct __attribute__((packed)) PackedBf {
  unsigned char c;
  unsigned int bf : 8;
  unsigned char d;
};
struct __attribute__((aligned(16))) RelocRecord {
  int tag;
  int *ptr;
};
struct __attribute__((packed)) PackedIntArray {
  char c;
  int b[3];
};

static int reloc_target = 41;
static struct AlignedA g_arr[3] = {{10}, {20}, {30}};
static struct Nested g_nested = {1, {40}, 50};
static int *g_nested_ptr = &g_nested.a.x;
static struct RelocRecord g_relocs[2] = {{1, &reloc_target}, {2, 0}};
static int *g_reloc_field = &g_relocs[1].tag;
_Alignas(64) _Alignas(16) int g_rep16 = 7;
_Alignas(64) _Alignas(0) int g_rep0 = 8;

static struct AlignedA bump_a(struct AlignedA a, int d) {
  a.x += d;
  return a;
}
static struct MemberAligned bump_ma(struct MemberAligned m) {
  m.x += 3;
  return m;
}
static struct Packed bump_p(struct Packed p) {
  p.i += 4;
  return p;
}
static struct PackedNest bump_pn(struct PackedNest n) {
  n.p.i += 5;
  n.tail += 1;
  return n;
}

int main(void) {
  ASSERT(16, (int)sizeof(struct AlignedA));
  ASSERT(16, (int)_Alignof(struct AlignedA));
  ASSERT(48, (int)sizeof(struct Nested));
  ASSERT(32, (int)sizeof(struct MemberAligned));
  ASSERT(5, (int)sizeof(struct Packed));
  ASSERT(12, (int)sizeof(struct PackedNest));
  ASSERT(4, (int)_Alignof(struct PackedNest));
  ASSERT(16, (int)sizeof(struct RelocRecord));
  ASSERT(13, (int)sizeof(struct PackedIntArray));
  ASSERT(0, (int)((unsigned long)&g_arr[0] % 16));
  ASSERT(16, (int)((unsigned long)&g_arr[1] - (unsigned long)&g_arr[0]));
  struct Nested n = {5, {6}, 7};
  ASSERT(16, (int)((unsigned long)&n.a - (unsigned long)&n));
  ASSERT(32, (int)((unsigned long)&n.y - (unsigned long)&n));
  ASSERT(0, (int)((unsigned long)&n.a % 16));
  ASSERT(1, g_nested_ptr == &g_nested.a.x);
  *g_nested_ptr = 43;
  ASSERT(43, g_nested.a.x);
  struct MemberAligned ma = {1, 0, 3};
  ASSERT(16, (int)((unsigned long)&ma.x - (unsigned long)&ma));
  ASSERT(20, (int)((unsigned long)&ma.y - (unsigned long)&ma));
  ASSERT(0, (int)((unsigned long)&ma.x % 16));
  ma.x = 9;
  ma.x += 5;
  ma.x++;
  ++ma.x;
  ASSERT(16, ma.x);
  ASSERT(0, (int)((unsigned long)&g_rep16 % 64));
  ASSERT(0, (int)((unsigned long)&g_rep0 % 64));
  ASSERT(7, g_rep16);
  ASSERT(8, g_rep0);
  _Alignas(256) int l_align256 = 13;
  ASSERT(0, (int)((unsigned long)&l_align256 % 256));
  ASSERT(13, l_align256);
  static _Alignas(128) int l_align128 = 14;
  ASSERT(0, (int)((unsigned long)&l_align128 % 128));
  struct AlignedA l_arr[3] = {{11}, {22}, {33}};
  ASSERT(16, (int)((unsigned long)&l_arr[1] - (unsigned long)&l_arr[0]));
  ASSERT(33, l_arr[2].x);
  struct PackedNest pn = {1, {2, 3}, 4};
  ASSERT(1, (int)((unsigned long)&pn.p - (unsigned long)&pn));
  ASSERT(2, (int)((unsigned long)&pn.p.i - (unsigned long)&pn));
  ASSERT(8, (int)((unsigned long)&pn.tail - (unsigned long)&pn));
  struct PackedIntArray pia = {1, {2, 3, 4}};
  struct PackedIntArray *pp = &pia;
  ASSERT(1, (int)((unsigned long)&pp->b[0] - (unsigned long)&pia));
  ASSERT(5, (int)((unsigned long)&pp->b[1] - (unsigned long)&pia));
  pp->b[1]++;
  ASSERT(4, pp->b[1]);
  pp->b[2] += 7;
  ASSERT(11, pp->b[2]);

  // Packed bitfields preserve neighboring fields.
  struct PackedBf pbf = {0x5a, 0xa5, 0x3c};
  ASSERT(2, (int)((unsigned long)&pbf.d - (unsigned long)&pbf));
  pbf.bf += 0x10;
  ASSERT(0xb5, (int)pbf.bf);
  pbf.bf++;
  ASSERT(0xb6, (int)pbf.bf);
  unsigned char *pbf_bytes = (unsigned char *)&pbf;
  ASSERT(0x5a, pbf_bytes[0]);
  ASSERT(0xb6, pbf_bytes[1]);
  ASSERT(0x3c, pbf_bytes[2]);
  ASSERT(0, (int)((unsigned long)&g_relocs[0] % 16));
  ASSERT(16, (int)((unsigned long)&g_relocs[1] - (unsigned long)&g_relocs[0]));
  ASSERT(8,
         (int)((unsigned long)&g_relocs[0].ptr - (unsigned long)&g_relocs[0]));
  ASSERT(1, g_relocs[0].ptr == &reloc_target);
  ASSERT(41, *g_relocs[0].ptr);
  ASSERT(1, g_relocs[1].ptr == 0);
  ASSERT(1, g_reloc_field == &g_relocs[1].tag);
  struct AlignedA ba2 = bump_a((struct AlignedA){20}, 4);
  ASSERT(24, ba2.x);
  struct MemberAligned bma = {1, 8, 3};
  struct MemberAligned bma2 = bump_ma(bma);
  ASSERT(11, bma2.x);
  ASSERT(8, bma.x);
  ASSERT(3, bma2.y);
  struct Packed bp2 = bump_p((struct Packed){1, 7});
  ASSERT(11, bp2.i);
  struct PackedNest bpn = {1, {2, 6}, 4};
  struct PackedNest bpn2 = bump_pn(bpn);
  ASSERT(11, bpn2.p.i);
  ASSERT(5, bpn2.tail);

  printf("OK\n");
  return 0;
}
