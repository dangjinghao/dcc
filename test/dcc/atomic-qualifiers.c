#include <stdatomic.h>

int main(void) {
  int data[2] = {10, 20};
  volatile _Atomic(int *) ap = data;
  volatile _Atomic(int) ai = 1;
  volatile _Atomic(int) *pai = &ai;

  _Static_assert(_Generic(&ap, volatile _Atomic(int *) *: 1, default: 0),
                 "atomic pointer level");
  _Static_assert(!_Generic(&ap, volatile _Atomic(int) **: 1, default: 0),
                 "atomic int pointer level");
  _Static_assert(_Generic(&pai, volatile _Atomic(int) **: 1, default: 0),
                 "pointer to volatile atomic int level");
  _Static_assert(sizeof(ap) == sizeof(int *), "atomic pointer size");

  atomic_store(&ap, data + 1);
  if (atomic_load(&ap) != data + 1 || *atomic_load(&ap) != 20)
    return 1;
  atomic_store_explicit(&ap, data, memory_order_release);
  if (*atomic_load_explicit(&ap, memory_order_acquire) != 10)
    return 2;

  *pai = 2;
  if (*pai != 2)
    return 3;
  (*pai)++;
  if (*pai != 3)
    return 4;
  if (atomic_fetch_add(pai, 4) != 3 || atomic_load(pai) != 7)
    return 5;
  atomic_store_explicit(pai, 8, memory_order_relaxed);
  if (atomic_load_explicit(pai, memory_order_acquire) != 8)
    return 6;
  return 0;
}
