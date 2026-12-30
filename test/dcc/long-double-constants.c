#include "test.h"

struct LDRecord {
  int tag;
  long double value;
};

union LDUnion {
  long double value;
  unsigned char bytes[16];
};

long double g_literal = 0x1.000000000000001p0L;
volatile long double g_volatile = 0x1.000000000000001p0L;
long double g_folded = 1.0L + 0x1p-60L;
long double g_signed = -0x1.000000000000001p0L;
long double g_array[2] = {0x1.000000000000001p0L, -0x1.000000000000001p0L};
struct LDRecord g_record = {7, 0x1.000000000000001p0L};
union LDUnion g_union = {0x1.000000000000001p0L};
long double g_large = 0x1p4000L;

static void check_payload(long double *p, unsigned long lo, unsigned long hi) {
  unsigned long words[2] = {0, 0};
  memcpy(words, p, 10);
  ASSERT(1, words[0] == lo);
  ASSERT(1, words[1] == hi);
}

int main(void) {
  unsigned long one_lo = 0x8000000000000008UL;
  unsigned long one_hi = 0x3fffUL;

  volatile long double local = 0x1.000000000000001p0L;
  ASSERT(1, local != 1.0L);
  ASSERT(1, local - 1.0L == 0x1p-60L);
  long double local_copy = local;
  check_payload(&local_copy, one_lo, one_hi);

  check_payload(&g_literal, one_lo, one_hi);
  ASSERT(1, g_literal != 1.0L);
  long double volatile_copy = g_volatile;
  check_payload(&volatile_copy, one_lo, one_hi);
  ASSERT(1, g_volatile != 1.0L);

  check_payload(&g_folded, one_lo, one_hi);
  ASSERT(1, g_folded != 1.0L);
  long double folded_local = 1.0L + 0x1p-60L;
  check_payload(&folded_local, one_lo, one_hi);

  check_payload(&g_signed, one_lo, 0xbfffUL);
  ASSERT(1, g_signed != -1.0L);
  volatile long double local_signed = -0x1.000000000000001p0L;
  long double signed_copy = local_signed;
  check_payload(&signed_copy, one_lo, 0xbfffUL);

  check_payload(&g_array[0], one_lo, one_hi);
  check_payload(&g_array[1], one_lo, 0xbfffUL);
  long double local_array[2] = {0x1.000000000000001p0L, 0x1p4000L};
  check_payload(&local_array[0], one_lo, one_hi);
  check_payload(&local_array[1], 0x8000000000000000UL, 0x4f9fUL);

  check_payload(&g_record.value, one_lo, one_hi);
  ASSERT(1, g_record.tag == 7);
  struct LDRecord local_record = {3, 0x1.000000000000001p0L};
  ASSERT(1, local_record.tag == 3);
  check_payload(&local_record.value, one_lo, one_hi);

  check_payload(&g_union.value, one_lo, one_hi);
  unsigned char *raw = (unsigned char *)&g_union;
  ASSERT(1, raw[0] == 0x08);
  ASSERT(1, raw[7] == 0x80);
  ASSERT(1, raw[8] == 0xff);
  ASSERT(1, raw[9] == 0x3f);
  for (int i = 10; i < 16; i++)
    ASSERT(1, raw[i] == 0);

  long double min_subnormal = 0x1p-16445L;
  check_payload(&min_subnormal, 1, 0);
  long double low_bit = 0x1.0000000000000002p0L;
  check_payload(&low_bit, 0x8000000000000001UL, 0x3fffUL);

  check_payload(&g_large, 0x8000000000000000UL, 0x4f9fUL);
  long double large_local = 0x1p4000L;
  check_payload(&large_local, 0x8000000000000000UL, 0x4f9fUL);
  ASSERT(1, large_local / 0x1p3999L == 2.0L);

  printf("OK\n");
  return 0;
}
