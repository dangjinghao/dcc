#include "test.h"

static void *file_self = &file_self;
static int file_size = sizeof(file_size);

static int local_static_self(void) {
  static void *slot = &slot;
  static int size = sizeof(size);
  return (void *)slot == (void *)&slot && size == (int)sizeof(int);
}

int main(void) {
  ASSERT(1, (void *)file_self == (void *)&file_self);
  ASSERT(4, file_size);
  ASSERT(1, local_static_self());
  int local_self = sizeof(local_self);
  ASSERT(4, local_self);
  printf("OK\n");
  return 0;
}
