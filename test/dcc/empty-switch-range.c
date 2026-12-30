#include "test.h"

int endpoints(unsigned n) {
  switch (n) {
  case -1 ... 0:
    return 1;
  default:
    return 0;
  }
}

int fallthrough(unsigned n) {
  int r = 0;
  switch (n) {
  case 5:
    r = 4;
  case -1 ... 0:
    r += 2;
    break;
  default:
    r = 9;
  }
  return r;
}

int main(void) {
  ASSERT(0, endpoints(0));
  ASSERT(0, endpoints(~0u));
  ASSERT(0, endpoints(1));
  ASSERT(6, fallthrough(5));
  ASSERT(9, fallthrough(0));
  ASSERT(9, fallthrough(~0u));
  ASSERT(9, fallthrough(1));
  printf("OK\n");
  return 0;
}
