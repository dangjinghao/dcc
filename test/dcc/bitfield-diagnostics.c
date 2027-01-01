#include "test.h"

enum Color {
  RED,
  GREEN,
  BLUE,
};

struct Bits {
  _Bool flag : 1;
  enum Color color : 2;
  int : 0;
  int : 3;
  int x : 4;
};

int main(void) {
  struct Bits bits = {0};
  bits.flag = 1;
  bits.color = GREEN;
  bits.x = 7;
  ASSERT(1, bits.flag);
  ASSERT(GREEN, bits.color);
  ASSERT(7, bits.x);

  // Only direct bit-field operands are rejected by sizeof/_Alignof.
  ASSERT(4, sizeof(+bits.x));
  ASSERT(4, sizeof((int)bits.x));
  ASSERT(4, __alignof__(+bits.x));
  ASSERT(4, __alignof__((int)bits.x));

  printf("OK\n");
  return 0;
}
