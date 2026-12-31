#include "test.h"
#include <stdatomic.h>

#define TYPEOF_IS(expr, type)                                                  \
  ASSERT(1, __builtin_types_compatible_p(typeof(expr), type))

static int calls;

static _Atomic int *ptr_once(_Atomic int *p) {
  calls++;
  return p;
}

static int *expected_once(int *p) {
  calls++;
  return p;
}

static int value_once(int v) {
  calls++;
  return v;
}

static int order_once(memory_order order) {
  calls++;
  return (int)order;
}

static int order_sets_expected(int *expected, int value, memory_order order) {
  *expected = value;
  return (int)order;
}

static void load_store_orders(void) {
  atomic_int x = 0;
  TYPEOF_IS(atomic_load(&x), int);
  TYPEOF_IS(atomic_store(&x, 1), void);
  atomic_store_explicit(&x, 10, memory_order_relaxed);
  ASSERT(10, atomic_load_explicit(&x, memory_order_relaxed));
  atomic_store_explicit(&x, 11, memory_order_release);
  ASSERT(11, atomic_load_explicit(&x, memory_order_consume));
  ASSERT(11, atomic_load_explicit(&x, memory_order_acquire));
  atomic_store_explicit(&x, 12, memory_order_seq_cst);
  ASSERT(12, atomic_load_explicit(&x, memory_order_seq_cst));
  atomic_store(&x, 13);
  ASSERT(13, atomic_load(&x));
  atomic_store_explicit(&x, 3.75, memory_order_relaxed);
  ASSERT(3, atomic_load(&x));
}

static void exchange_and_flag(void) {
  atomic_int x = 5;
  TYPEOF_IS(atomic_exchange(&x, 1), int);
  ASSERT(5, atomic_exchange_explicit(&x, 9, memory_order_relaxed));
  ASSERT(9, x);
  ASSERT(9, atomic_exchange_explicit(&x, 10, memory_order_consume));
  ASSERT(10, atomic_exchange_explicit(&x, 11, memory_order_acquire));
  ASSERT(11, atomic_exchange_explicit(&x, 12, memory_order_release));
  ASSERT(12, atomic_exchange_explicit(&x, 13, memory_order_acq_rel));
  ASSERT(13, atomic_exchange_explicit(&x, 14, memory_order_seq_cst));
  ASSERT(14, atomic_exchange(&x, 15));
  ASSERT(15, x);

  _Atomic _Bool b = 0;
  TYPEOF_IS(atomic_load(&b), _Bool);
  atomic_store_explicit(&b, 5, memory_order_release);
  ASSERT(1, atomic_load_explicit(&b, memory_order_acquire));
  ASSERT(1, atomic_exchange_explicit(&b, 0, memory_order_acq_rel));
  ASSERT(0, b);

  atomic_flag flag;
  atomic_flag_clear(&flag);
  ASSERT(0, atomic_flag_test_and_set(&flag));
  ASSERT(1, atomic_flag_test_and_set_explicit(&flag, memory_order_acquire));
  atomic_flag_clear(&flag);
  ASSERT(0, atomic_flag_test_and_set_explicit(&flag, memory_order_seq_cst));
  atomic_flag_clear_explicit(&flag, memory_order_release);
  ASSERT(0, atomic_flag_test_and_set(&flag));
}

static void narrow_volatile_pointer(void) {
  _Atomic unsigned char uc = 250;
  TYPEOF_IS(atomic_load(&uc), unsigned char);
  atomic_store_explicit(&uc, 0x1ff, memory_order_relaxed);
  ASSERT(255, atomic_load_explicit(&uc, memory_order_acquire));
  ASSERT(255, atomic_exchange_explicit(&uc, 2, memory_order_release));
  ASSERT(2, uc);

  _Atomic signed short ss = -5;
  TYPEOF_IS(atomic_load(&ss), short);
  atomic_store_explicit(&ss, 7, memory_order_release);
  ASSERT(7, atomic_load_explicit(&ss, memory_order_acquire));
  ASSERT(7, atomic_exchange(&ss, -8));
  ASSERT(-8, ss);

  _Atomic volatile int vi = 0;
  atomic_store_explicit(&vi, 4, memory_order_release);
  ASSERT(4, atomic_load_explicit(&vi, memory_order_acquire));
  ASSERT(4, atomic_exchange_explicit(&vi, 5, memory_order_acq_rel));
  ASSERT(5, vi);

  int arr[2] = {1, 2};
  _Atomic(int *) p = arr;
  int *q = arr + 1;
  TYPEOF_IS(atomic_load(&p), int *);
  atomic_store_explicit(&p, q, memory_order_relaxed);
  ASSERT(1, atomic_load_explicit(&p, memory_order_acquire) == q);
  ASSERT(1, atomic_exchange_explicit(&p, arr, memory_order_seq_cst) == q);
  ASSERT(1, p == arr);
  int *expected = arr;
  ASSERT(1, atomic_compare_exchange_strong_explicit(
                &p, &expected, q, memory_order_seq_cst, memory_order_acquire));
  ASSERT(1, p == q);
  ASSERT(1, expected == arr);
  expected = arr;
  ASSERT(0, atomic_compare_exchange_weak_explicit(&p, &expected, arr,
                                                  memory_order_acq_rel,
                                                  memory_order_acquire));
  ASSERT(1, expected == q);
  ASSERT(1, p == q);
}

static void compare_exchange_orders(void) {
  atomic_int x = 10;
  int expected = 99;
  ASSERT(0, atomic_compare_exchange_strong_explicit(
                &x, &expected, 20, memory_order_seq_cst, memory_order_acquire));
  ASSERT(10, expected);
  ASSERT(10, x);

  expected = 10;
  ASSERT(1, atomic_compare_exchange_strong_explicit(
                &x, &expected, 20, memory_order_acq_rel, memory_order_acquire));
  ASSERT(20, x);
  ASSERT(10, expected);

  expected = 20;
  ASSERT(1, atomic_compare_exchange_strong_explicit(
                &x, &expected, 30, memory_order_release, memory_order_relaxed));
  ASSERT(30, x);

  expected = 0;
  ASSERT(0, atomic_compare_exchange_strong(&x, &expected, 40));
  ASSERT(30, expected);
  ASSERT(30, x);
  ASSERT(1, atomic_compare_exchange_strong(&x, &expected, 40));
  ASSERT(40, x);

  expected = 40;
  while (!atomic_compare_exchange_weak(&x, &expected, 50))
    ;
  ASSERT(50, x);

  // Both order arguments are evaluated before expected is loaded.
  atomic_store(&x, 30);
  expected = 0;
  ASSERT(1, atomic_compare_exchange_strong_explicit(
                &x, &expected, 40,
                (memory_order)order_sets_expected(&expected, 30,
                                                  memory_order_seq_cst),
                memory_order_acquire));
  ASSERT(40, x);

  atomic_store(&x, 50);
  expected = 0;
  ASSERT(1, atomic_compare_exchange_strong_explicit(
                &x, &expected, 60, memory_order_seq_cst,
                (memory_order)order_sets_expected(&expected, 50,
                                                  memory_order_acquire)));
  ASSERT(60, x);
}

static void float_atomics(void) {
  typedef _Atomic float atomic_float;
  typedef _Atomic double atomic_double;

  atomic_float f = 1.5f;
  TYPEOF_IS(atomic_load(&f), float);
  atomic_store_explicit(&f, 2.5, memory_order_relaxed);
  ASSERT(1, atomic_load_explicit(&f, memory_order_acquire) == 2.5f);
  ASSERT(1, atomic_exchange_explicit(&f, 3.5f, memory_order_acq_rel) == 2.5f);
  ASSERT(1, f == 3.5f);
  float fexp = 3.5f;
  ASSERT(1, atomic_compare_exchange_strong_explicit(
                &f, &fexp, 4.5f, memory_order_seq_cst, memory_order_acquire));
  ASSERT(1, f == 4.5f);
  fexp = 0.0f;
  ASSERT(0, atomic_compare_exchange_weak_explicit(
                &f, &fexp, 5.5f, memory_order_release, memory_order_relaxed));
  ASSERT(1, fexp == 4.5f);
  ASSERT(1, f == 4.5f);

  atomic_double d = 10.25;
  TYPEOF_IS(atomic_load(&d), double);
  atomic_store_explicit(&d, 20.5, memory_order_release);
  ASSERT(1, atomic_load_explicit(&d, memory_order_acquire) == 20.5);
  ASSERT(1, atomic_exchange_explicit(&d, 30.75, memory_order_seq_cst) == 20.5);
  ASSERT(1, d == 30.75);
  double dexp = 1.0;
  ASSERT(0, atomic_compare_exchange_strong_explicit(
                &d, &dexp, 40.0, memory_order_seq_cst, memory_order_relaxed));
  ASSERT(1, dexp == 30.75);
  ASSERT(1, d == 30.75);
}

static void dynamic_arguments_once(void) {
  atomic_int x = 7;
  calls = 0;
  ASSERT(7, atomic_load_explicit(
                ptr_once(&x), (memory_order)order_once(memory_order_acquire)));
  ASSERT(2, calls);

  calls = 0;
  atomic_store_explicit(ptr_once(&x), value_once(8),
                        (memory_order)order_once(memory_order_release));
  ASSERT(8, x);
  ASSERT(3, calls);

  calls = 0;
  ASSERT(8, atomic_exchange_explicit(
                ptr_once(&x), value_once(9),
                (memory_order)order_once(memory_order_acq_rel)));
  ASSERT(9, x);
  ASSERT(3, calls);

  int expected = 9;
  calls = 0;
  ASSERT(1, atomic_compare_exchange_strong_explicit(
                ptr_once(&x), expected_once(&expected), value_once(10),
                (memory_order)order_once(memory_order_seq_cst),
                (memory_order)order_once(memory_order_acquire)));
  ASSERT(10, x);
  ASSERT(5, calls);

  expected = 99;
  calls = 0;
  ASSERT(0, atomic_compare_exchange_strong_explicit(
                ptr_once(&x), expected_once(&expected), value_once(11),
                memory_order_seq_cst,
                (memory_order)order_once(memory_order_relaxed)));
  ASSERT(10, expected);
  ASSERT(10, x);
  ASSERT(4, calls);
}

int main(void) {
  load_store_orders();
  exchange_and_flag();
  narrow_volatile_pointer();
  compare_exchange_orders();
  float_atomics();
  dynamic_arguments_once();
  printf("OK\n");
  return 0;
}
