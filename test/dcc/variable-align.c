#include "test.h"

#define CHECK_ALIGN(name, align)                                               \
  do {                                                                         \
    ASSERT(align, __alignof__(name));                                          \
    ASSERT(0, (int)((unsigned long)&(name) % (align)));                        \
  } while (0)

typedef int Wide __attribute__((aligned(32)));
struct Pair {
  char c;
  int x;
};
__attribute__((aligned(64))) struct Pair pair;
Wide wide;
_Static_assert(sizeof(struct Pair) == 8 && _Alignof(struct Pair) == 4,
               "aligned variable changed type");

__attribute__((aligned(32))) int prefix;
int postfix __attribute__((__aligned__(64)));
int isolated __attribute__((aligned(64))), plain;
__attribute__((aligned(32))) int mixed_a __attribute__((aligned(64))), mixed_b;
__attribute__((aligned(64))) int mixed_c __attribute__((aligned(16))), mixed_d;
_Alignas(8) __attribute__((aligned(128))) int alignas_mix;
extern __attribute__((aligned(64))) int redecl;
int redecl;
extern __attribute__((aligned(32))) int redecl2;
__attribute__((aligned(128))) int redecl2;
__attribute__((aligned)) int bare;
int bare_postfix __attribute__((aligned));

static void statics(void) {
  static __attribute__((aligned(64))) int sa, sb;
  static int sc __attribute__((__aligned__(128)));
  CHECK_ALIGN(sa, 64);
  CHECK_ALIGN(sb, 64);
  CHECK_ALIGN(sc, 128);
}

int main(void) {
  CHECK_ALIGN(pair, 64);
  CHECK_ALIGN(wide, 32);
  CHECK_ALIGN(prefix, 32);
  CHECK_ALIGN(postfix, 64);
  CHECK_ALIGN(isolated, 64);
  CHECK_ALIGN(plain, 4);
  CHECK_ALIGN(mixed_a, 64);
  CHECK_ALIGN(mixed_b, 32);
  CHECK_ALIGN(mixed_c, 64);
  CHECK_ALIGN(mixed_d, 64);
  CHECK_ALIGN(alignas_mix, 128);
  CHECK_ALIGN(redecl, 64);
  CHECK_ALIGN(redecl2, 128);
  CHECK_ALIGN(bare, 16);
  CHECK_ALIGN(bare_postfix, 16);
  statics();
  __attribute__((aligned(32))) int local_a, local_b;
  int local_post __attribute__((aligned(64)));
  _Alignas(8) __attribute__((aligned(128))) int local_alignas;
  CHECK_ALIGN(local_a, 32);
  CHECK_ALIGN(local_b, 32);
  CHECK_ALIGN(local_post, 64);
  CHECK_ALIGN(local_alignas, 128);
  printf("OK\n");
  return 0;
}
