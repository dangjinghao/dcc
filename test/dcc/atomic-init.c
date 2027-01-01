#include "test.h"
#include <stdatomic.h>

static int static_value = 7;
static atomic_int static_int = ATOMIC_VAR_INIT(42);
static _Atomic(int *) static_ptr = ATOMIC_VAR_INIT(&static_value);

int main(void) {
  int local_value = 9;
  atomic_int automatic_int = ATOMIC_VAR_INIT(++local_value);
  _Atomic(int *) automatic_ptr = ATOMIC_VAR_INIT(&local_value);

  ASSERT(42, static_int);
  ASSERT(1, static_ptr == &static_value);
  ASSERT(7, *static_ptr);
  ASSERT(10, automatic_int);
  ASSERT(1, automatic_ptr == &local_value);
  ASSERT(10, *automatic_ptr);

  int index = 0, value = 20;
  atomic_int items[2];
  atomic_init(&items[index++], ++value);
  ASSERT(1, index);
  ASSERT(21, value);
  ASSERT(21, items[0]);

  _Atomic(int *) initialized_ptr;
  atomic_init(&initialized_ptr, &local_value);
  ASSERT(1, initialized_ptr == &local_value);

  ASSERT(1,
         __builtin_types_compatible_p(typeof(atomic_init(&items[0], 0)), void));

  printf("OK\n");
  return 0;
}
