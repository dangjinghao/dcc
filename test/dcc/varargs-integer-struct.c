#include "test.h"
#include <stdarg.h>

struct s7 {
  char x[7];
};

struct s9 {
  char x[9];
};

struct __attribute__((packed)) packed_s {
  char c;
  int x;
};

struct s24 {
  char x[24];
};

static struct s7 g7 = {"abcdefg"};
static struct s9 g9a = {"ABCDEFGHI"};
static struct s9 g9b = {"JKLMNOPQR"};
static struct s9 g9c = {"STUVWXYZ0"};
static struct packed_s gpacked = {'c', 0x12345678};
static struct s24 g24 = {"0123456789abcdefghijklmn"};

static void check_registers(int tag, ...) {
  va_list ap, copy;
  va_start(ap, tag);
  struct s7 v7 = va_arg(ap, struct s7);
  va_copy(copy, ap);
  struct s9 v9 = va_arg(ap, struct s9);
  struct s9 v9_copy = va_arg(copy, struct s9);
  ASSERT(0, memcmp(v7.x, g7.x, sizeof(g7.x)));
  ASSERT(0, memcmp(v9.x, g9a.x, sizeof(g9a.x)));
  ASSERT(0, memcmp(v9_copy.x, g9a.x, sizeof(g9a.x)));
  va_end(copy);
  va_end(ap);
}

static void check_split(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  struct s9 a = va_arg(ap, struct s9);
  struct s9 b = va_arg(ap, struct s9);
  struct s9 c = va_arg(ap, struct s9);
  int tail = va_arg(ap, int);
  ASSERT(0, memcmp(a.x, g9a.x, sizeof(g9a.x)));
  ASSERT(0, memcmp(b.x, g9b.x, sizeof(g9b.x)));
  ASSERT(0, memcmp(c.x, g9c.x, sizeof(g9c.x)));
  ASSERT(42, tail);
  va_end(ap);
}

static void check_stack(int a, int b, int c, int d, int e, int f, ...) {
  va_list ap, copy;
  va_start(ap, f);
  struct s9 v9 = va_arg(ap, struct s9);
  va_copy(copy, ap);
  int tail = va_arg(ap, int);
  struct s7 v7 = va_arg(ap, struct s7);
  int tail_copy = va_arg(copy, int);
  struct s7 v7_copy = va_arg(copy, struct s7);
  ASSERT(0, memcmp(v9.x, g9b.x, sizeof(g9b.x)));
  ASSERT(77, tail);
  ASSERT(77, tail_copy);
  ASSERT(0, memcmp(v7.x, g7.x, sizeof(g7.x)));
  ASSERT(0, memcmp(v7_copy.x, g7.x, sizeof(g7.x)));
  va_end(copy);
  va_end(ap);
}

static void check_memory(int tag, ...) {
  va_list ap;
  va_start(ap, tag);
  struct packed_s p = va_arg(ap, struct packed_s);
  int tail = va_arg(ap, int);
  struct s24 big = va_arg(ap, struct s24);
  int tail2 = va_arg(ap, int);
  ASSERT('c', p.c);
  ASSERT(0x12345678, p.x);
  ASSERT(99, tail);
  ASSERT(0, memcmp(big.x, g24.x, sizeof(g24.x)));
  ASSERT(100, tail2);
  va_end(ap);
}

int main(void) {
  check_registers(0, g7, g9a);
  check_split(0, g9a, g9b, g9c, 42);
  check_stack(1, 2, 3, 4, 5, 6, g9b, 77, g7);
  check_memory(0, gpacked, 99, g24, 100);
  printf("OK\n");
  return 0;
}
