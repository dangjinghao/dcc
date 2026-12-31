#include "test.h"

int f_unsigned(unsigned n) {
  switch (n) {
  case -1:
    return 7;
  }
  return 0;
}

int f_long(long n) {
  switch (n) {
  case 4294967296L:
    return 7;
  }
  return 0;
}

int f_ulong(unsigned long n) {
  switch (n) {
  case 18446744073709551615UL:
    return 9;
  default:
    return 0;
  }
}

int f_unsigned_range(unsigned n) {
  switch (n) {
  case -2 ... - 1:
    return 1;
  default:
    return 0;
  }
}

int f_signed_range(int n) {
  switch (n) {
  case -2 ... 1:
    return 2;
  default:
    return 0;
  }
}

int f_long_range(long n) {
  switch (n) {
  case 4294967294L ... 4294967297L:
    return 3;
  default:
    return 0;
  }
}

struct Bits {
  unsigned small : 3;
  unsigned full : 32;
};

int f_bits(unsigned small, unsigned full) {
  struct Bits bits = {small, full};
  int r = 0;
  switch (bits.small) {
  case 7:
    r += 1;
    break;
  }
  switch (bits.full) {
  case -1:
    r += 2;
    break;
  default:
    break;
  }
  return r;
}

int switch_side_effect;

int side_effect_control(int n) {
  switch_side_effect++;
  return n;
}

int f_mixed(int n) {
  int r = 0;
  switch (side_effect_control(n)) {
  case 1:
  case 2 ... 4:
    r += 10;
  case 5:
    r += 1;
    break;
  case 6 ... 8:
    r += 100;
    break;
  default:
    r += 1000;
  }
  return r;
}

int main(void) {
  ASSERT(7, f_unsigned(~0u));
  ASSERT(0, f_unsigned(0));
  ASSERT(7, f_long(4294967296L));
  ASSERT(0, f_long(0));
  ASSERT(9, f_ulong(~0UL));
  ASSERT(0, f_ulong(0));
  ASSERT(1, f_unsigned_range(~1u));
  ASSERT(1, f_unsigned_range(~0u));
  ASSERT(0, f_unsigned_range(0));
  ASSERT(2, f_signed_range(-2));
  ASSERT(2, f_signed_range(1));
  ASSERT(0, f_signed_range(2));
  ASSERT(3, f_long_range(4294967294L));
  ASSERT(3, f_long_range(4294967297L));
  ASSERT(0, f_long_range(4294967298L));
  ASSERT(3, f_bits(7, ~0u));
  ASSERT(0, f_bits(0, 0));
  switch_side_effect = 0;
  ASSERT(11, f_mixed(1));
  ASSERT(11, f_mixed(4));
  ASSERT(1, f_mixed(5));
  ASSERT(100, f_mixed(7));
  ASSERT(1000, f_mixed(9));
  ASSERT(5, switch_side_effect);
  printf("OK\n");
  return 0;
}
