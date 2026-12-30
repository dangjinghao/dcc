#include "test.h"

static int repeated_normal(int n) {
  int s = 0;
  for (int i = 0; i < 3000; i++) {
    volatile int a[n];
    a[0] = i;
    s += a[0];
  }
  return s;
}

static int repeated_continue(int n) {
  int s = 0;
  for (int i = 0; i < 3000; i++) {
    volatile int a[n];
    a[0] = i;
    a[n - 1] = i + 1;
    if (i & 1) {
      s += a[0];
      continue;
    }
    s += a[0] + a[n - 1];
  }
  return s;
}

static int repeated_break(int n) {
  int s = 0;
  for (int outer = 0; outer < 1500; outer++) {
    int a[n];
    a[0] = outer;
    for (int i = 0; i < 10; i++) {
      int b[n];
      b[0] = i;
      s += a[0] + b[0];
      if (i == 2)
        break;
    }
    // Break from the inner VLA scope must keep the outer VLA alive.
    s += a[0];
  }
  return s;
}

static int repeated_goto(int n) {
  int i = 0;
  int s = 0;
again: {
  int a[n];
  a[0] = i;
  s += a[0];
  i++;
  if (i < 3000)
    goto again;
}
  return s;
}

static int backward_goto(int n) {
  int i = 0;
  int s = 0;
loop:;
  int a[n];
  a[0] = i;
  a[n - 1] = i;
  s += a[0];
  i++;
  if (i < 3000)
    goto loop;
  return s;
}

static int nested_scopes(int n) {
  int s = 0;
  for (int i = 0; i < 1000; i++) {
    int a[n];
    a[0] = i;
    {
      int b[n];
      b[0] = i + 1;
      {
        int c[n];
        c[0] = i + 2;
        s += c[0];
      }
      s += a[0] + b[0];
    }
    s += a[0];
  }
  return s;
}

static int for_init_vla(int n) {
  int s = 0;
  for (int k = 0; k < 3000; k++) {
    for (int a[n], i = 0; i < 3; i++) {
      if (i == 0) {
        a[0] = 7;
        continue;
      }
      if (i == 1) {
        int b[n];
        b[0] = 99;
        s += b[0];
        continue;
      }
      s += a[0];
    }
  }
  return s;
}

static int for_init_break(int n) {
  int s = 0;
  for (int k = 0; k < 3000; k++) {
    for (int a[n], i = 0; i < 5; i++) {
      a[0] = i;
      s += a[0];
      if (i == 1)
        break;
    }
  }
  return s;
}

static int stmt_expr_vla(int n) {
  int s = 0;
  for (int i = 0; i < 3000; i++) {
    int v = ({
      int a[n];
      a[0] = i;
      a[n - 1] = 1;
      a[0] + a[n - 1];
    });
    s += v;
  }
  return s;
}

static int clobber_stack(void) {
  volatile int buf[64];
  for (int i = 0; i < 64; i++)
    buf[i] = i;
  return buf[0];
}

static int explicit_alloca_lifetime(int n) {
  char *p;
  {
    int a[n];
    a[0] = 5;
    p = alloca(16);
    p[0] = 7;
    p[1] = 9;
  }
  clobber_stack();
  return p[0] * 10 + p[1];
}

int main(void) {
  ASSERT(4498500, repeated_normal(1024));
  ASSERT(6748500, repeated_continue(1024));
  ASSERT(4501500, repeated_break(1024));
  ASSERT(4498500, repeated_goto(1024));
  ASSERT(4498500, backward_goto(1024));
  ASSERT(2001000, nested_scopes(1024));
  ASSERT(318000, for_init_vla(1024));
  ASSERT(3000, for_init_break(1024));
  ASSERT(4501500, stmt_expr_vla(1024));
  ASSERT(79, explicit_alloca_lifetime(1024));

  printf("OK\n");
  return 0;
}
