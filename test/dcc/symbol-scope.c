#include "test.h"

// Inner extern shadows a parameter, then the parameter is restored.
int shadow_param(int x) {
  {
    extern int x;
    x = 7;
  }
  return x;
}

// Inner ordinary variable shadows a parameter, then the parameter is restored.
int shadow_param_local(int x) {
  {
    int x = 11;
    if (x != 11)
      return 0;
  }
  return x;
}

// Inner extern shadows a typedef, then the typedef is restored.
int shadow_typedef(void) {
  typedef int T;
  {
    extern int T;
    T = 9;
  }
  T local = 3;
  return local;
}

// Inner extern shadows a local and shares the later global definition.
int shadow_local(void) {
  int y = 4;
  {
    extern int y;
    y = 8;
  }
  return y;
}

// Block-scope prototype shares the later function definition.
int call_add(int v) {
  int add(int, int);
  return add(v, 2);
}

int x = 1;
int T = 1;
int y = 1;
int add(int a, int b) { return a + b; }

int get_x(void) { return x; }
int get_T(void) { return T; }
int get_y(void) { return y; }

int main() {
  ASSERT(1, shadow_param(1));
  ASSERT(9, shadow_param_local(9));
  ASSERT(7, get_x());
  ASSERT(3, shadow_typedef());
  ASSERT(9, get_T());
  ASSERT(4, shadow_local());
  ASSERT(8, get_y());
  ASSERT(5, call_add(3));
  printf("OK\n");
  return 0;
}
