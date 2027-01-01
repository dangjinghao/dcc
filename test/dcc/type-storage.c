#include "test.h"

typedef int Wide __attribute__((aligned(32)));
typedef int *P __attribute__((aligned(16)));
typedef int A[4] __attribute__((aligned(32)));
typedef _Atomic(int) AI __attribute__((aligned(16)));
struct S;
typedef struct S WideS __attribute__((aligned(32)));
struct S {
  int x;
};

struct __attribute__((aligned)) RecordBefore {
  char c;
};
struct RecordAfter {
  char c;
} __attribute__((__aligned__));

typedef __attribute__((aligned(32))) struct S PrefixWideS;
typedef int Single __attribute__((aligned)), Plain;
typedef int Small __attribute__((aligned(2)));

int main() {
  ASSERT(32, _Alignof(Wide));
  ASSERT(4, sizeof(Wide));
  ASSERT(4, _Alignof(int));

  ASSERT(16, _Alignof(P));
  ASSERT(8, sizeof(P));
  ASSERT(8, _Alignof(int *));

  ASSERT(32, _Alignof(A));
  ASSERT(16, sizeof(A));
  ASSERT(4, _Alignof(int[4]));

  ASSERT(16, _Alignof(AI));
  ASSERT(4, sizeof(AI));

  ASSERT(32, _Alignof(WideS));
  ASSERT(32, _Alignof(PrefixWideS));
  ASSERT(4, _Alignof(struct S));
  ASSERT(4, sizeof(WideS));

  ASSERT(16, sizeof(struct RecordBefore));
  ASSERT(16, _Alignof(struct RecordBefore));
  ASSERT(16, sizeof(struct RecordAfter));
  ASSERT(16, _Alignof(struct RecordAfter));

  ASSERT(16, _Alignof(Single));
  ASSERT(4, _Alignof(Plain));
  ASSERT(2, _Alignof(Small));

  WideS x = {7};
  ASSERT(7, x.x);

  printf("OK\n");
  return 0;
}
