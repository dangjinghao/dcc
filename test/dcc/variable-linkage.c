#include "test.h"

// File-scope extern inherits the static declaration's internal linkage.
static int file_static = 10;
extern int file_static;

// Block-scope extern inherits the visible file static's internal linkage.
int bump_file_static(void) {
  extern int file_static;
  file_static += 5;
  return file_static;
}

// Block-scope statics with the same name are independent objects.
int counter_a(void) {
  static int count = 1;
  return ++count;
}

int counter_b(void) {
  static int count = 5;
  return ++count;
}

// A block-scope static may shadow a file static independently.
static int shadowed = 100;
int bump_block_static(void) {
  static int shadowed = 20;
  return ++shadowed;
}

int main() {
  ASSERT(10, file_static);
  ASSERT(15, bump_file_static());
  ASSERT(15, file_static);
  ASSERT(2, counter_a());
  ASSERT(3, counter_a());
  ASSERT(6, counter_b());
  ASSERT(7, counter_b());
  ASSERT(21, bump_block_static());
  ASSERT(22, bump_block_static());
  ASSERT(100, shadowed);
  printf("OK\n");
  return 0;
}
