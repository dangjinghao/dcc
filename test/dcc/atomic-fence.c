#include "test.h"
#include <stdatomic.h>

#define TYPEOF_IS(expr, type)                                                  \
  ASSERT(1, __builtin_types_compatible_p(typeof(expr), type))

static int calls;

static int order_once(memory_order order) {
  calls++;
  return (int)order;
}

static void constant_fences(void) {
  TYPEOF_IS(atomic_thread_fence(memory_order_relaxed), void);
  TYPEOF_IS(atomic_thread_fence(memory_order_consume), void);
  TYPEOF_IS(atomic_thread_fence(memory_order_acquire), void);
  TYPEOF_IS(atomic_thread_fence(memory_order_release), void);
  TYPEOF_IS(atomic_thread_fence(memory_order_acq_rel), void);
  TYPEOF_IS(atomic_thread_fence(memory_order_seq_cst), void);

  TYPEOF_IS(atomic_signal_fence(memory_order_relaxed), void);
  TYPEOF_IS(atomic_signal_fence(memory_order_consume), void);
  TYPEOF_IS(atomic_signal_fence(memory_order_acquire), void);
  TYPEOF_IS(atomic_signal_fence(memory_order_release), void);
  TYPEOF_IS(atomic_signal_fence(memory_order_acq_rel), void);
  TYPEOF_IS(atomic_signal_fence(memory_order_seq_cst), void);

  atomic_thread_fence(memory_order_relaxed);
  atomic_thread_fence(memory_order_consume);
  atomic_thread_fence(memory_order_acquire);
  atomic_thread_fence(memory_order_release);
  atomic_thread_fence(memory_order_acq_rel);
  atomic_thread_fence(memory_order_seq_cst);

  atomic_signal_fence(memory_order_relaxed);
  atomic_signal_fence(memory_order_consume);
  atomic_signal_fence(memory_order_acquire);
  atomic_signal_fence(memory_order_release);
  atomic_signal_fence(memory_order_acq_rel);
  atomic_signal_fence(memory_order_seq_cst);
}

static void dynamic_fences(void) {
  for (int order = memory_order_relaxed; order <= memory_order_seq_cst;
       order++) {
    calls = 0;
    atomic_thread_fence((memory_order)order_once((memory_order)order));
    ASSERT(1, calls);

    calls = 0;
    atomic_signal_fence((memory_order)order_once((memory_order)order));
    ASSERT(1, calls);
  }
}

int main(void) {
  constant_fences();
  dynamic_fences();
  printf("OK\n");
  return 0;
}
