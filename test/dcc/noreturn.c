#include "test.h"
#include <stdnoreturn.h>

_Noreturn void merged(void);
void merged(void) { exit(0); }

void later(void) { exit(0); }
_Noreturn void later(void);

noreturn void from_header(void) { exit(0); }

struct Pair {
  int a;
  int b;
};
_Noreturn struct Pair pair_decl(void);
struct Pair pair_decl(void) { exit(0); }

typedef void plain_fn(void);

int main(void) {
  ASSERT(1, __builtin_types_compatible_p(typeof(merged), plain_fn));
  ASSERT(1, __builtin_types_compatible_p(typeof(later), plain_fn));
  ASSERT(1, __builtin_types_compatible_p(typeof(from_header), plain_fn));
  plain_fn *fp = merged;
  (void)fp;
  printf("OK\n");
  return 0;
}
