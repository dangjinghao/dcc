#include <assert.h>

static int calls;

static int side_effect(void) {
  return ++calls;
}

static int add1(int x) { return x + 1; }

struct Incomplete;

int main(void) {
  int a[3] = {4, 5, 6};

  // Arrays and functions decay in the controlling expression.
  assert(_Generic(a, int[3]: 1, int *: 2, default: 3) == 2);
  assert(_Generic(add1, int (*)(int): 1, default: 0) == 1);

  // The controlling expression and unselected associations are not evaluated.
  calls = 0;
  assert(_Generic(side_effect(), int: 10, default: (side_effect(), 20)) == 10);
  assert(calls == 0);
  assert(_Generic(0 && side_effect(), int: 10, default: 0) == 10);
  assert(_Generic(1 || side_effect(), int: 10, default: 0) == 10);
  assert(calls == 0);

  // Only the selected expression is evaluated.
  calls = 0;
  assert(_Generic(side_effect(), int: (side_effect(), 30), default: 0) == 30);
  assert(calls == 1);

  // The selected expression keeps its lvalue category.
  int x = 1;
  _Generic(0, int: x, default: 0) = 7;
  assert(x == 7);

  // default can appear anywhere and is selected only when no type matches.
  assert(_Generic(0L, default: 2, int: 1) == 2);
  assert(_Generic(0, default: 2, int: 1) == 1);

  // Legal pointer associations, including a pointer to an incomplete type.
  struct Incomplete *ip = 0;
  int (*pa)[3] = &a;
  assert(_Generic(a, int *: 1, default: 0) == 1);
  assert(_Generic(ip, struct Incomplete *: 1, default: 0) == 1);
  assert(_Generic(pa, int (*)[3]: 1, default: 0) == 1);

  return 0;
}
