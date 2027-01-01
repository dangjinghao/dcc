#include "test.h"

__attribute__((always_inline)) static inline int always_add(int x) {
  return x + 1;
}

int __attribute__((__always_inline__)) always_alias(int x) {
  return x + 2;
}

int __attribute__((noinline)) never_sub(int x) {
  return x - 1;
}

int __attribute__((__noinline__)) never_alias(int x) {
  return x - 2;
}

// Redeclarations accumulate the GNU inline policy.
int redecl_always(int);
int redecl_always(int) __attribute__((always_inline));
int redecl_always(int x) { return x + 3; }

int redecl_never(int) __attribute__((noinline));
int redecl_never(int x) { return x - 3; }

// Conflicts warn and follow Clang's noinline-wins rule.
int conflict_first(int) __attribute__((always_inline));
int conflict_first(int) __attribute__((noinline));
int conflict_first(int x) { return x + 4; }

int conflict_second(int) __attribute__((noinline));
int conflict_second(int) __attribute__((always_inline));
int conflict_second(int x) { return x - 4; }

// Prefix attributes are shared; postfix attributes stay on their declarator.
__attribute__((always_inline)) int prefix_a(int x), prefix_b(int x);
int prefix_a(int x) { return x + 5; }
int prefix_b(int x) { return x + 6; }

int postfix_a(int x) __attribute__((noinline)), postfix_b(int x);
int postfix_a(int x) { return x + 7; }
int postfix_b(int x) { return x + 8; }

// Ordinary functions and attributes ignored on non-functions.
int plain_function(int x) { return x + 9; }
int ignored_var __attribute__((always_inline)) = 1;
int ignored_noinline __attribute__((__noinline__)) = 2;

// A pure C11 inline definition needs an available_externally body for
// always_inline; its direct call is inlined, so no external definition exists.
inline __attribute__((always_inline)) int pure_inline_always(int x) {
  return x + 10;
}

inline int plain_inline(int x) { return x + 11; }

int main(void) {
  ASSERT(2, always_add(1));
  ASSERT(3, always_alias(1));
  ASSERT(9, never_sub(10));
  ASSERT(8, never_alias(10));
  ASSERT(4, redecl_always(1));
  ASSERT(7, redecl_never(10));
  ASSERT(14, conflict_first(10));
  ASSERT(6, conflict_second(10));
  ASSERT(6, prefix_a(1));
  ASSERT(8, prefix_b(2));
  ASSERT(17, postfix_a(10));
  ASSERT(10, postfix_b(2));
  ASSERT(10, plain_function(1));
  ASSERT(1, ignored_var);
  ASSERT(2, ignored_noinline);
  ASSERT(11, pure_inline_always(1));
  printf("OK\n");
  return 0;
}
