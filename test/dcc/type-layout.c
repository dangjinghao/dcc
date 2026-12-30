#include "test.h"

struct Late;
typedef struct Late Late;
struct Late {
  int a;
  long b;
};

union LateUnion;
union LateUnion {
  char bytes[9];
  int word;
};

struct AlignedFwd;
struct __attribute__((aligned(16))) AlignedFwd {
  char a;
  int b;
};

struct PackedFwd;
struct __attribute__((packed)) PackedFwd {
  char a;
  int b;
};

struct Merged;
struct __attribute__((aligned(8), packed)) Merged {
  char a;
  int b;
};

struct Flex {
  int len;
  int data[];
};
struct Flex flex_small = {1, {11}};
struct Flex flex_large = {3, {21, 22, 23}};

struct ZeroFlex {
  int len;
  int data[0];
};
struct ZeroFlex zero_flex = {1};

int main() {
  ASSERT(16, sizeof(struct Late));
  ASSERT(16, sizeof(Late));
  ASSERT(8, _Alignof(struct Late));
  ASSERT(12, sizeof(union LateUnion));
  ASSERT(4, _Alignof(union LateUnion));

  ASSERT(16, sizeof(struct AlignedFwd));
  ASSERT(16, _Alignof(struct AlignedFwd));
  ASSERT(5, sizeof(struct PackedFwd));
  ASSERT(1, _Alignof(struct PackedFwd));
  ASSERT(8, sizeof(struct Merged));
  ASSERT(8, _Alignof(struct Merged));

  struct Pair {
    int a;
    long b;
  };
  struct Pair arr[2][3];
  ASSERT(96, sizeof(arr));
  ASSERT(8, _Alignof(arr));

  ASSERT(4, sizeof(struct Flex));
  ASSERT(4, sizeof(flex_small));
  ASSERT(4, sizeof(flex_large));
  ASSERT(1, __builtin_types_compatible_p(typeof(flex_small), struct Flex));
  struct Flex *flex_ptr = &flex_large;
  ASSERT(4, sizeof(*flex_ptr));
  ASSERT(4, (int)((char *)(flex_ptr + 1) - (char *)flex_ptr));
  struct Flex flex_copy = {0};
  flex_copy = flex_large;
  ASSERT(3, flex_copy.len);
  ASSERT(4, sizeof(flex_copy));

  ASSERT(1, flex_small.len);
  ASSERT(11, flex_small.data[0]);
  ASSERT(3, flex_large.len);
  ASSERT(21, flex_large.data[0]);
  ASSERT(23, flex_large.data[2]);
  ASSERT(0, sizeof(zero_flex.data));

  int n = 2;
  int m = 3;
  long long vla[n];
  ASSERT(16, sizeof(vla));
  ASSERT(8, _Alignof(vla));
  ASSERT(8, _Alignof(long long[n]));

  struct Pair pairs[n];
  ASSERT(32, sizeof(pairs));
  ASSERT(8, _Alignof(pairs));
  ASSERT(8, _Alignof(struct Pair[n]));

  int grid[n][m];
  ASSERT(24, sizeof(grid));
  ASSERT(4, _Alignof(grid));
  ASSERT(4, _Alignof(int[n][m]));

  printf("OK\n");
  return 0;
}
