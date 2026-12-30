#include "test.h"
#include <stdatomic.h>

#define TYPEOF_IS(expr, type)                                                  \
  ASSERT(1, __builtin_types_compatible_p(typeof(expr), type))

struct Pair {
  long a;
  long b;
};

static int calls;

static _Atomic int *ptr_once(_Atomic int *p) {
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

static void integer_fetches(void) {
  atomic_int x = 10;
  ASSERT(10, atomic_fetch_add(&x, 5));
  ASSERT(15, x);
  ASSERT(15, atomic_fetch_sub(&x, 3));
  ASSERT(12, x);

  x = 0xAA;
  ASSERT(0xAA, atomic_fetch_and(&x, 0x0F));
  ASSERT(0x0A, x);
  ASSERT(0x0A, atomic_fetch_or(&x, 0xA0));
  ASSERT(0xAA, x);
  ASSERT(0xAA, atomic_fetch_xor(&x, 0xFF));
  ASSERT(0x55, x);

  x = 1;
  ASSERT(1, atomic_fetch_add_explicit(&x, 1, memory_order_relaxed));
  ASSERT(2, x);
  ASSERT(2, atomic_fetch_sub_explicit(&x, 1, memory_order_consume));
  ASSERT(1, x);
  ASSERT(1, atomic_fetch_and_explicit(&x, 1, memory_order_acquire));
  ASSERT(1, x);
  ASSERT(1, atomic_fetch_or_explicit(&x, 2, memory_order_release));
  ASSERT(3, x);
  ASSERT(3, atomic_fetch_xor_explicit(&x, 1, memory_order_acq_rel));
  ASSERT(2, x);
  ASSERT(2, atomic_fetch_add_explicit(&x, 0, memory_order_seq_cst));
  ASSERT(2, x);

  // Explicit arguments and a dynamic order each evaluate exactly once.
  x = 5;
  calls = 0;
  ASSERT(5, atomic_fetch_add_explicit(ptr_once(&x), value_once(3),
                                      order_once(memory_order_release)));
  ASSERT(8, x);
  ASSERT(3, calls);

  // Numeric operands are converted to the unqualified integer result type.
  x = 10;
  ASSERT(10, atomic_fetch_add(&x, 2.5));
  ASSERT(12, x);
}

static void narrow_and_signed(void) {
  _Atomic unsigned char uc = 250;
  TYPEOF_IS(atomic_fetch_add(&uc, 10), unsigned char);
  unsigned char old = atomic_fetch_add(&uc, 10);
  ASSERT(250, old);
  ASSERT(4, uc);
  ASSERT(4, atomic_fetch_sub(&uc, 5));
  ASSERT(255, uc);

  _Atomic signed char sc = 127;
  signed char old_s = atomic_fetch_add(&sc, 1);
  ASSERT(127, old_s);
  ASSERT(-128, sc);
  ASSERT(-128, atomic_fetch_sub(&sc, 1));
  ASSERT(127, sc);

  _Atomic int si = 2147483647;
  ASSERT(2147483647, atomic_fetch_add(&si, 1));
  ASSERT(-2147483647 - 1, si);
}

static void volatile_fetch(void) {
  _Atomic volatile int v = 7;
  ASSERT(7, atomic_fetch_add(&v, 2));
  ASSERT(9, v);
  volatile _Atomic unsigned char vc = 255;
  ASSERT(255, atomic_fetch_add(&vc, 1));
  ASSERT(0, vc);
}

static void pointer_fetch(void) {
  int arr[4] = {10, 20, 30, 40};
  _Atomic(int *) p = arr + 2;
  TYPEOF_IS(atomic_fetch_add(&p, 1), int *);
  int *old = atomic_fetch_add(&p, 1);
  ASSERT(1, old == arr + 2);
  ASSERT(1, p == arr + 3);
  old = atomic_fetch_sub(&p, 2);
  ASSERT(1, old == arr + 3);
  ASSERT(1, p == arr + 1);
  old = atomic_fetch_add(&p, -1);
  ASSERT(1, old == arr + 1);
  ASSERT(1, p == arr);

  struct Pair pairs[4] = {{1, 2}, {3, 4}, {5, 6}, {7, 8}};
  _Atomic(struct Pair *) q = pairs + 1;
  struct Pair *old_pair = atomic_fetch_add(&q, 1);
  ASSERT(1, old_pair == pairs + 1);
  ASSERT(1, q == pairs + 2);
  old_pair = atomic_fetch_sub(&q, -1);
  ASSERT(1, old_pair == pairs + 2);
  ASSERT(1, q == pairs + 3);

  int width = 3;
  int grid[2][width];
  grid[0][0] = 11;
  grid[1][0] = 22;
  _Atomic(int(*)[width]) rp = grid;
  int(*old_row)[width] = atomic_fetch_add(&rp, 1);
  ASSERT(1, old_row == grid);
  ASSERT(1, rp == grid + 1);
  ASSERT(22, (*rp)[0]);
  old_row = atomic_fetch_sub(&rp, 1);
  ASSERT(1, old_row == grid + 1);
  ASSERT(1, rp == grid);
}

int main(void) {
  integer_fetches();
  narrow_and_signed();
  volatile_fetch();
  pointer_fetch();
  printf("OK\n");
  return 0;
}
