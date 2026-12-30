#include "test.h"

enum Forward;
enum Forward *forward_ptr_fn(enum Forward *p) { return &*p; }
typedef enum Forward Forward;
typedef const enum Forward *ConstForwardPtr;

extern enum Forward forward_fn(enum Forward);
extern enum Forward forward_var;
extern const enum Forward *forward_ptr;

struct ForwardHolder {
  enum Forward (*callback)(enum Forward);
  const enum Forward *value;
};

enum Forward {
  FORWARD_ZERO,
  FORWARD_ONE,
  FORWARD_NEG = -1,
};

enum Forward forward_fn(enum Forward value) { return value; }

int main(void) {
  enum Forward value = FORWARD_ONE;
  const enum Forward *cp = &value;
  ConstForwardPtr cpp = cp;
  struct ForwardHolder holder = {forward_fn, cp};

  ASSERT(4, sizeof(enum Forward));
  ASSERT(4, sizeof(Forward));
  ASSERT(4, (int)sizeof(*cp));
  ASSERT(1, (int)*cp);
  ASSERT(1, (int)*cpp);
  ASSERT(1, (int)holder.callback(value));
  ASSERT(1, (int)*holder.value);
  ASSERT(1, forward_ptr_fn(&value) == &value);
  ASSERT(-1, (int)FORWARD_NEG);

  {
    enum Forward;
    enum Forward *inner = 0;
    enum Forward {
      INNER_ONE = 1,
      INNER_TWO,
    };
    enum Forward local = INNER_TWO;
    inner = &local;
    ASSERT(2, (int)*inner);
    ASSERT(4, sizeof(enum Forward));
    ASSERT(1, __builtin_types_compatible_p(enum Forward, typeof(local)));
    ASSERT(0, __builtin_types_compatible_p(enum Forward, Forward));
  }

  {
    enum Forward *outer_ref = 0;
    enum Forward {
      BLOCK_VALUE = 9,
    };
    enum Forward local = BLOCK_VALUE;
    enum Forward *inner_ref = &local;
    ASSERT(9, (int)*inner_ref);
    ASSERT(1, __builtin_types_compatible_p(typeof(outer_ref), Forward *));
    ASSERT(0, __builtin_types_compatible_p(typeof(inner_ref),
                                            typeof(outer_ref)));
  }

  printf("OK\n");
  return 0;
}
