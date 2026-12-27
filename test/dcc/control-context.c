#include "test.h"

int main() {
  // Loop containing switch: continue skips switch, break leaves switch.
  int r = 0;
  for (int i = 0; i < 5; i++) {
    switch (i) {
    case 1:
      continue;
    case 2:
      switch (i) {
      case 2:
        break;
      }
      r += 3;
      break;
    default:
      break;
    }
    r += 1;
  }
  ASSERT(7, r);

  // Switch containing loop: break/continue stay in loop, then outer switch
  // resumes.
  int a = 0, b = 0;
  switch (1) {
  case 1: {
    for (int i = 0; i < 5; i++) {
      if (i == 2)
        continue;
      if (i == 4)
        break;
      a += i;
    }
    b = 1;
    break;
  }
  case 2:
    b = 2;
    break;
  default:
    b = 3;
  }
  ASSERT(4, a);
  ASSERT(1, b);

  // Nested switch: outer case/default remain the targets afterwards.
  int c = 0, d = 0;
  switch (9) {
  case 1:
    switch (1) {
    case 1:
      c = 1;
      break;
    }
    d = 1;
    break;
  case 2:
    break;
  default:
    switch (2) {
    case 2:
      c = 2;
      break;
    }
    d = 9;
  }
  ASSERT(2, c);
  ASSERT(9, d);

  printf("OK\n");
  return 0;
}
