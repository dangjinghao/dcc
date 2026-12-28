#include "test.h"
#include <stdarg.h>

#define EQ(a, b) ASSERT(1, __builtin_types_compatible_p(a, b))
#define NE(a, b) ASSERT(0, __builtin_types_compatible_p(a, b))
#define TYPEOF_IS(e, t) EQ(typeof(e), t)

typedef enum { EA } E1;
typedef enum { EB } E2;

static signed char gs[] = "\xff\x80\x7f";
static unsigned char gu[] = "\xff\x80\x7f";
static signed char gsb[] = {"xy"};
static unsigned char gub[] = {"xy"};

int np_fn();
int np_int_fn(int);
int np_char_fn(char);
int np_schar_fn(signed char);
int np_ll_fn(long long);
int np_ull_fn(unsigned long long);

static int check_promotions(int n, ...) {
  va_list ap;
  va_start(ap, n);
  int a = va_arg(ap, int);
  long long b = va_arg(ap, long long);
  unsigned long long c = va_arg(ap, unsigned long long);
  va_end(ap);
  return a == -1 && b == 1234567890123LL && c == 0xffffffffffffffffULL;
}

int main() {
  // Type identities and distinct/same enumerations.
  EQ(char, char);
  NE(char, signed char);
  NE(char, unsigned char);
  NE(short, unsigned short);
  NE(int, unsigned int);
  NE(long, unsigned long);
  NE(long, long long);
  NE(unsigned long, unsigned long long);
  EQ(E1, E1);
  NE(E1, E2);

  // Suffixes and constant type selection, including high-bit hex.
  TYPEOF_IS(1, int);
  TYPEOF_IS(1L, long);
  TYPEOF_IS(1LL, long long);
  TYPEOF_IS(1U, unsigned int);
  TYPEOF_IS(1UL, unsigned long);
  TYPEOF_IS(1ULL, unsigned long long);
  TYPEOF_IS(1LLU, unsigned long long);
  TYPEOF_IS(1uLL, unsigned long long);
  TYPEOF_IS(1Lu, unsigned long);
  TYPEOF_IS(2147483648, long);
  TYPEOF_IS(0x80000000, unsigned int);
  TYPEOF_IS(0xffffffff, unsigned int);
  TYPEOF_IS(0x8000000000000000, unsigned long);
  TYPEOF_IS(0xffffffffffffffff, unsigned long);
  TYPEOF_IS(0x8000000000000000LL, unsigned long long);
  TYPEOF_IS(0xffffffffffffffffULL, unsigned long long);
  ASSERT(1, 0xffffffffffffffffULL == -1ULL);
  ASSERT(1, (long long)0x8000000000000000ULL < 0);

  // Integer promotions, arithmetic conversions, mixed long long/unsigned long.
  TYPEOF_IS((char)1 + 0, int);
  TYPEOF_IS((signed char)1 + 0, int);
  TYPEOF_IS((unsigned char)1 + 0, int);
  TYPEOF_IS((short)1 + 0, int);
  TYPEOF_IS((unsigned short)1 + 0, int);
  TYPEOF_IS((_Bool)1 + 0, int);
  TYPEOF_IS(1 + 1U, unsigned int);
  TYPEOF_IS(1L + 1U, long);
  TYPEOF_IS(1LL + 1U, long long);
  TYPEOF_IS(1LL + 1UL, unsigned long long);
  TYPEOF_IS(1L + 1UL, unsigned long);
  TYPEOF_IS(1UL + 1ULL, unsigned long long);
  ASSERT(0, -1 < 1U);
  ASSERT(0, -1LL < 1UL);
  ASSERT(1, ((long long)1 + (unsigned long)1) == 2ULL);

  // Sign and zero extension.
  signed char sc = -1;
  unsigned char uc = 255;
  short ss = -1;
  unsigned short us = 65535;
  ASSERT(-1, (int)sc);
  ASSERT(255, (int)uc);
  ASSERT(-1, (int)ss);
  ASSERT(65535, (int)us);
  ASSERT(1, (long long)sc == -1LL);
  ASSERT(1, (unsigned long long)sc == ~0ULL);
  ASSERT(1, (long long)(signed char)0x80 == -128LL);
  ASSERT(1, (long long)us == 65535LL);

  // Signed/unsigned char arrays initialized from narrow strings.
  ASSERT(4, (int)sizeof(gs));
  ASSERT(-1, gs[0]);
  ASSERT(-128, gs[1]);
  ASSERT(127, gs[2]);
  ASSERT(0, gs[3]);
  ASSERT(4, (int)sizeof(gu));
  ASSERT(255, gu[0]);
  ASSERT(128, gu[1]);
  ASSERT(127, gu[2]);
  ASSERT(0, gu[3]);
  ASSERT(3, (int)sizeof(gsb));
  ASSERT('y', gsb[1]);
  ASSERT(0, gsb[2]);
  ASSERT(3, (int)sizeof(gub));
  ASSERT('y', gub[1]);
  ASSERT(0, gub[2]);

  // Default argument promotions and no-prototype compatibility.
  EQ(typeof(np_fn), typeof(np_int_fn));
  EQ(typeof(np_fn), typeof(np_ll_fn));
  EQ(typeof(np_fn), typeof(np_ull_fn));
  NE(typeof(np_fn), typeof(np_char_fn));
  NE(typeof(np_fn), typeof(np_schar_fn));
  ASSERT(1, check_promotions(3, (signed char)-1, 1234567890123LL,
                             0xffffffffffffffffULL));

  printf("OK\n");
  return 0;
}
