#include "test.h"

typedef void plain_fn(void);
typedef int pair_fn(int, int);

// Both GNU spellings across a leading declaration and a trailing definition.
__attribute__((noreturn)) void gnu_marked(void);
void gnu_marked(void) __attribute__((__noreturn__)) { exit(0); }

// Redeclaration after the definition still marks the shared function object.
void gnu_late_decl(void);
void gnu_late_decl(void) { exit(0); }
__attribute__((__noreturn__)) void gnu_late_decl(void);

// A block-scope extern redeclaration updates the same function object.
static void touch_block_extern(void) {
  extern void gnu_block(void) __attribute__((__noreturn__));
  (void)gnu_block;
}
void gnu_block(void) { exit(0); }

// Prefix attributes are shared by all declarators in the declaration.
__attribute__((noreturn)) void gnu_prefix_a(void), gnu_prefix_b(void);
void gnu_prefix_a(void) { exit(0); }
void gnu_prefix_b(void) { exit(0); }

// Postfix attributes belong only to their own declarator.
void gnu_postfix_marked(void) __attribute__((noreturn)),
    gnu_postfix_plain(void);
void gnu_postfix_marked(void) { exit(0); }
void gnu_postfix_plain(void) {}

// Repeated attributes are accepted without changing the type.
void gnu_repeated(void) __attribute__((noreturn, __noreturn__));
void gnu_repeated(void) __attribute__((noreturn)) { exit(0); }

// GNU noreturn on non-functions is diagnosed and ignored.
struct gnu_member_attrs {
  int __attribute__((noreturn)) a;
  int b __attribute__((__noreturn__));
};
int gnu_ignored_var __attribute__((noreturn)) = 3;
int gnu_plain_params(int __attribute__((noreturn)) x,
                     int y __attribute__((noreturn))) {
  return x + y;
}
int (*gnu_ignored_fp)(void) __attribute__((__noreturn__));

int main(void) {
  struct gnu_member_attrs members = {0, 0};

  ASSERT(1, __builtin_types_compatible_p(typeof(gnu_marked), plain_fn));
  ASSERT(1, __builtin_types_compatible_p(typeof(gnu_late_decl), plain_fn));
  ASSERT(1, __builtin_types_compatible_p(typeof(gnu_prefix_a), plain_fn));
  ASSERT(1, __builtin_types_compatible_p(typeof(gnu_prefix_b), plain_fn));
  ASSERT(1,
         __builtin_types_compatible_p(typeof(gnu_postfix_marked), plain_fn));
  ASSERT(1,
         __builtin_types_compatible_p(typeof(gnu_postfix_plain), plain_fn));
  ASSERT(1, __builtin_types_compatible_p(typeof(gnu_repeated), plain_fn));
  ASSERT(1, __builtin_types_compatible_p(typeof(gnu_plain_params), pair_fn));
  ASSERT(1, sizeof(members) == 8);
  ASSERT(3, gnu_ignored_var);
  ASSERT(5, gnu_plain_params(2, 3));
  ASSERT(1, gnu_ignored_fp == 0);
  gnu_postfix_plain();
  touch_block_extern();
  printf("OK\n");
  return 0;
}
