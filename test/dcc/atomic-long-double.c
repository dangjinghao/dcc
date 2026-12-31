#include "test.h"
#include <stdatomic.h>

_Atomic long double global_atomic = 0x1.000000000000001p0L;
_Atomic volatile long double global_volatile = -0x1.000000000000001p0L;
static _Atomic long double indexed_atomic[2];
static int index_eval_count;

static void check_payload(long double value, unsigned long lo,
                          unsigned long hi) {
  unsigned long words[2] = {0, 0};
  memcpy(words, &value, 10);
  ASSERT(1, words[0] == lo);
  ASSERT(1, words[1] == hi);
}

static int next_index(void) {
  index_eval_count++;
  return 0;
}

int main(void) {
  unsigned long one_lo = 0x8000000000000008UL;
  unsigned long one_hi = 0x3fffUL;
  unsigned long neg_one_hi = 0xbfffUL;
  long double value = 0x1.000000000000001p0L;

  long double loaded = atomic_load(&global_atomic);
  check_payload(loaded, one_lo, one_hi);
  ASSERT(1, loaded != 1.0L);

  atomic_store(&global_atomic, -value);
  check_payload(atomic_load(&global_atomic), one_lo, neg_one_hi);
  atomic_store(&global_atomic, value);
  check_payload(atomic_load(&global_atomic), one_lo, one_hi);

  _Atomic long double local = 1.0L;
  atomic_store(&local, value);
  check_payload(atomic_load(&local), one_lo, one_hi);
  ASSERT(1, atomic_load(&local) != 1.0L);
  ASSERT(1, atomic_load(&local) - 1.0L == 0x1p-60L);
  atomic_store_explicit(&local, -value, memory_order_release);
  check_payload(atomic_load_explicit(&local, memory_order_acquire), one_lo,
                neg_one_hi);
  atomic_store(&local, value);
  check_payload(atomic_load_explicit(&local, memory_order_seq_cst), one_lo,
                one_hi);

  _Atomic volatile long double local_volatile = value;
  check_payload(atomic_load(&local_volatile), one_lo, one_hi);
  atomic_store(&local_volatile, -value);
  check_payload(atomic_load(&local_volatile), one_lo, neg_one_hi);

  check_payload(global_volatile, one_lo, neg_one_hi);
  global_volatile = value;
  check_payload(atomic_load(&global_volatile), one_lo, one_hi);

  long double assigned = (global_atomic = value);
  check_payload(assigned, one_lo, one_hi);

  index_eval_count = 0;
  assigned = (indexed_atomic[next_index()] = -value);
  ASSERT(1, index_eval_count == 1);
  check_payload(assigned, one_lo, neg_one_hi);
  check_payload(indexed_atomic[0], one_lo, neg_one_hi);

  printf("OK\n");
  return 0;
}
