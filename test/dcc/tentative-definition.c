#include "test.h"

int zero;
int zero;
int late_init;
int late_init = 5;
int early_init = 6;
int early_init;
extern int extern_init = 7;
extern int extern_init;
int extern_late;
extern int extern_late = 8;

int one_element[];
int known_after[];
int known_after[2];
int keep_type[4];
extern int keep_type[];
static int internal_zero;
static int internal_zero;
static int internal_known[2];
static int internal_known[];

int main() {
  ASSERT(0, zero);
  ASSERT(5, late_init);
  ASSERT(6, early_init);
  ASSERT(7, extern_init);
  ASSERT(8, extern_late);
  ASSERT(0, one_element[0]);
  ASSERT(8, sizeof(known_after));
  ASSERT(16, sizeof(keep_type));
  ASSERT(8, sizeof(internal_known));
  ASSERT(0, internal_zero);
  printf("OK\n");
  return 0;
}
