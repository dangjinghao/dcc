#include "test.h"
#include <stdatomic.h>

atomic_flag global_flag = ATOMIC_FLAG_INIT;
atomic_int global_int;
_Atomic(int *) global_ptr;
_Atomic long double global_ld;

int main(void) {
  ASSERT(2, ATOMIC_BOOL_LOCK_FREE);
  ASSERT(2, ATOMIC_CHAR_LOCK_FREE);
  ASSERT(2, ATOMIC_CHAR16_T_LOCK_FREE);
  ASSERT(2, ATOMIC_CHAR32_T_LOCK_FREE);
  ASSERT(2, ATOMIC_WCHAR_T_LOCK_FREE);
  ASSERT(2, ATOMIC_SHORT_LOCK_FREE);
  ASSERT(2, ATOMIC_INT_LOCK_FREE);
  ASSERT(2, ATOMIC_LONG_LOCK_FREE);
  ASSERT(2, ATOMIC_LLONG_LOCK_FREE);
  ASSERT(2, ATOMIC_POINTER_LOCK_FREE);

  ASSERT(0, atomic_flag_test_and_set(&global_flag));
  ASSERT(1, atomic_flag_test_and_set(&global_flag));
  atomic_flag_clear(&global_flag);
  ASSERT(0, atomic_flag_test_and_set(&global_flag));

  atomic_flag local_flag = ATOMIC_FLAG_INIT;
  ASSERT(0, atomic_flag_test_and_set(&local_flag));
  ASSERT(1, atomic_flag_test_and_set(&local_flag));
  atomic_flag_clear(&local_flag);
  ASSERT(0, atomic_flag_test_and_set(&local_flag));
  atomic_flag_clear_explicit(&local_flag, memory_order_release);
  ASSERT(0,
         atomic_flag_test_and_set_explicit(&local_flag, memory_order_acquire));

  atomic_int local_int = 0;
  atomic_char local_char = 0;
  atomic_short local_short = 0;
  atomic_llong local_llong = 0;
  _Atomic(float) local_float = 0;
  _Atomic(double) local_double = 0;
  _Atomic(int *) local_ptr = 0;
  _Atomic(long double) local_ld;
  const _Atomic(int) const_int = 0;
  volatile _Atomic(long) volatile_long = 0;
  _Atomic(int) array[1] = {0};

  ASSERT(1, atomic_is_lock_free(&global_int));
  ASSERT(1, atomic_is_lock_free(&global_ptr));
  ASSERT(0, atomic_is_lock_free(&global_ld));
  ASSERT(1, atomic_is_lock_free(&local_int));
  ASSERT(1, atomic_is_lock_free(&local_char));
  ASSERT(1, atomic_is_lock_free(&local_short));
  ASSERT(1, atomic_is_lock_free(&local_llong));
  ASSERT(1, atomic_is_lock_free(&local_float));
  ASSERT(1, atomic_is_lock_free(&local_double));
  ASSERT(1, atomic_is_lock_free(&local_ptr));
  ASSERT(0, atomic_is_lock_free(&local_ld));
  ASSERT(1, atomic_is_lock_free(&const_int));
  ASSERT(1, atomic_is_lock_free(&volatile_long));
  ASSERT(1, atomic_is_lock_free(array));
  ASSERT(1, _Generic(atomic_is_lock_free(&local_int), _Bool: 1, default: 0));

  printf("OK\n");
  return 0;
}
