#include "test.h"

#define IS_VOID_PTR(x) _Generic((x), void *: 1, default: 0)

enum { FRAME_ZERO = 0 };

static int same_frame_twice(void) {
  void *a = __builtin_frame_address(0);
  void *b = __builtin_frame_address(FRAME_ZERO);
  return a && b && a == b;
}

int main(void) {
  void *frame = __builtin_frame_address(0);
  void *zero = __builtin_frame_address(FRAME_ZERO);
  void *expr_zero = __builtin_frame_address(1 - 1);
  ASSERT(1, IS_VOID_PTR(frame));
  ASSERT(1, IS_VOID_PTR(__builtin_frame_address(0)));
  ASSERT(1, frame != 0);
  ASSERT(1, frame == zero);
  ASSERT(1, frame == expr_zero);
  ASSERT(1, same_frame_twice());
  printf("OK\n");
  return 0;
}
