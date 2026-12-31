#include "test.h"

int hidden_var __attribute__((visibility("hidden"))) = 11;
__attribute__((visibility("default"))) int default_var = 22;
__attribute__((__visibility__("hidden"))) int hidden_prefix_a = 1,
                                                  hidden_prefix_b = 2;
int isolated_a __attribute__((visibility("hidden"))),
    isolated_b = 4;

int hidden_func(void) __attribute__((visibility("hidden")));
int hidden_func(void) { return 31; }

int default_func(void) __attribute__((__visibility__("default")));
int default_func(void) __attribute__((visibility("default"))) { return 32; }

int trailing_def(void) __attribute__((visibility("hidden"))) { return 33; }

int asm_trailing_def(void) __asm__("visibility_asm_def")
    __attribute__((visibility("hidden"))) {
  return 34;
}

extern int merge_var __attribute__((visibility("hidden")));
extern int merge_var;
int merge_var = 35;

int merge_func(void) __attribute__((visibility("default")));
int merge_func(void);
int merge_func(void) __attribute__((visibility("default"))) { return 36; }

static int internal_var __attribute__((visibility("hidden"))) = 37;
static int internal_func(void) __attribute__((visibility("default"))) {
  return 38;
}

struct __attribute__((packed)) PackedVis {
  char c;
  int x;
};

static int local_visibility(void) {
  int local_var __attribute__((visibility("hidden"))) = 39;
  static int static_local __attribute__((visibility("default"))) = 40;
  return local_var + static_local;
}

int main(void) {
  ASSERT(11, hidden_var);
  ASSERT(22, default_var);
  ASSERT(1, hidden_prefix_a);
  ASSERT(2, hidden_prefix_b);
  ASSERT(4, isolated_b);
  ASSERT(31, hidden_func());
  ASSERT(32, default_func());
  ASSERT(33, trailing_def());
  ASSERT(34, asm_trailing_def());
  ASSERT(35, merge_var);
  ASSERT(36, merge_func());
  ASSERT(37, internal_var);
  ASSERT(38, internal_func());
  ASSERT(79, local_visibility());
  ASSERT(5, sizeof(struct PackedVis));
  printf("OK\n");
  return 0;
}
