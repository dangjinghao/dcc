#include <assert.h>
static_assert(sizeof(int) == 4, "header int size");
#undef assert
#include "test.h"

_Static_assert(sizeof(int) == 4, "int size");
static_assert(sizeof(long) == 8, "long size");

enum { VALUE = 7 };
_Static_assert(VALUE * 2 == 14, "constant expression");

int file_value = 3;
_Static_assert(sizeof(file_value) == 4, "file declaration visible");

struct Layout {
  char c;
  _Static_assert(sizeof(int) == 4, "struct member int size");
  int i;
  _Static_assert(_Alignof(int) == 4, "struct member int alignment");
};

union Overlay {
  _Static_assert(sizeof(long) == 8, "union member long size");
  char bytes[8];
  long value;
};

struct Nested {
  struct {
    _Static_assert(1, "nested struct assertion");
    int x;
  } inner;
  union {
    _Static_assert(1, "nested union assertion");
    int y;
  } choice;
};

int main(void) {
  _Static_assert(sizeof(char) == 1, "block char size");
  static_assert(1, "block static_assert");

  struct Layout s = {0};
  union Overlay u = {0};
  struct Nested n = {0};
  s.i = 42;
  u.value = 9;
  n.inner.x = 5;
  n.choice.y = 6;

  ASSERT(4, (char *)&s.i - (char *)&s);
  ASSERT(8, sizeof(struct Layout));
  ASSERT(4, _Alignof(struct Layout));
  ASSERT(8, sizeof(union Overlay));
  ASSERT(8, _Alignof(union Overlay));
  ASSERT(8, sizeof(struct Nested));
  ASSERT(42, s.i);
  ASSERT(9, u.value);
  ASSERT(5, n.inner.x);
  ASSERT(6, n.choice.y);

  printf("OK\n");
  return 0;
}
