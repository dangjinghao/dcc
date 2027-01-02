#include "test.h"

struct Small {
  int x;
  int y;
};

struct Large {
  int x;
  int y[9];
};

static int evals;

int main(void) {
  int fixed = ({ int temp1 = 2; temp1; }) - ({ int temp2 = 1; temp2; });
  ASSERT(1, fixed);

  fixed = ({ struct Large temp3; temp3.x = 2; temp3; }).x
          - ({ struct Large temp4; temp4.x = 1; temp4; }).x;
  ASSERT(1, fixed);

  evals = 0;
  int small = ({ evals++; struct Small s = {11, 22}; s; }).y;
  ASSERT(1, evals);
  ASSERT(22, small);

  evals = 0;
  int large =
      ({ evals++; struct Large s; s.x = 7; s.y[8] = 9; s; }).y[8];
  ASSERT(1, evals);
  ASSERT(9, large);

  printf("OK\n");
  return 0;
}
