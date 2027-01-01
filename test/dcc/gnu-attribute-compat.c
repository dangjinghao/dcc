#include "test.h"

#define ATTR __attribute__((__noinline__))

// stdcall spellings in trailing and leading declaration positions.
extern void stdcall_trailing(void) __attribute__((stdcall));
void __attribute__((__stdcall__)) stdcall_trailing(void) {}

void stdcall_leading(void) __attribute__((__stdcall__));
void __attribute__((stdcall)) stdcall_leading(void) {}

// A trial grouped-declarator parse must not emit a second warning.
int (__attribute__((stdcall)) *stdcall_pointer)(void);

static int actual_function(void) { return 42; }

int ATTR noinline_alias(void) { return 7; }

// Named grouped declarator with an attribute list before '*'.
int (ATTR *named_function_pointer)(void) = actual_function;

// Parenthesized attributes before a type still form a parameter list.
int apply_before_attr(int (ATTR int));
int apply_before_attr(int (*fn)(int)) { return fn(41); }

int apply_nested_attrs(
    int (__attribute__((noinline)) __attribute__((__noinline__)) int));
int apply_nested_attrs(int (*fn)(int)) { return fn(1); }

int apply_nested_parens(
    int (__attribute__((__format__(__printf__, 1, 2))) int));
int apply_nested_parens(int (*fn)(int)) { return fn(2); }

int __attribute__((warn_unused_result)) warn_unused_result_spelling(void) {
  return 10;
}
int __attribute__((unused)) unused_spelling(void) { return 11; }
int __attribute__((__unused__)) underscored_unused_spelling(void) { return 12; }
static inline int __attribute__((always_inline)) always_inline_spelling(void) {
  return 13;
}
static inline int __attribute__((__always_inline__))
underscored_always_inline_spelling(void) {
  return 14;
}

static int add_one(int x) { return x + 1; }

int main(void) {
  void *function_pointer = (void *)actual_function;

  int a = ((ATTR int (*)(void))function_pointer)();
  int b = ((int(ATTR *)(void))function_pointer)();
  ASSERT(42, a);
  ASSERT(42, b);

  ASSERT(42, named_function_pointer());
  ASSERT(7, noinline_alias());

  ASSERT(42, apply_before_attr(add_one));
  ASSERT(2, apply_nested_attrs(add_one));
  ASSERT(3, apply_nested_parens(add_one));

  ASSERT(10, warn_unused_result_spelling());
  ASSERT(11, unused_spelling());
  ASSERT(12, underscored_unused_spelling());
  ASSERT(13, always_inline_spelling());
  ASSERT(14, underscored_always_inline_spelling());

  stdcall_trailing();
  stdcall_leading();
  return 0;
}
