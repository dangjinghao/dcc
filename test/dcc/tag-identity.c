#include "test.h"

#define EQ(a, b) ASSERT(1, __builtin_types_compatible_p(a, b))
#define NE(a, b) ASSERT(0, __builtin_types_compatible_p(a, b))

struct Forward;
typedef struct Forward ForwardBefore;
struct Forward {
  int a;
  long b;
};
typedef struct Forward ForwardAfter;
struct Node {
  int value;
  struct Node *next;
};
typedef struct Node OuterNode;
struct Shadow {
  char c;
};
typedef struct Shadow OuterShadow;
struct {
  int x;
} anon_a, anon_same1, anon_same2;
struct {
  int x;
} anon_b;
typedef struct {
  int x;
  long y;
} AnonT1;
typedef struct {
  int x;
  long y;
} AnonT2;
enum Color { COLOR_RED = 1, COLOR_GREEN = 2 };
typedef enum Color OuterColor;
typedef enum { EA } E1;
typedef enum { EB } E2;
union ForwardUnion;
typedef union ForwardUnion ForwardUnionBefore;
union ForwardUnion {
  union ForwardUnion *next;
  long value;
  int small;
};
typedef union ForwardUnion ForwardUnionAfter;
union U1 {
  int x;
};
union U2 {
  int x;
};
struct Flex {
  int len;
  int data[];
};
struct Flex flex_a = {2, {10, 20}};
struct Flex flex_b = {3, {1, 2, 3}};

int main() {
  {
    struct Forward f;
    struct Forward *p = &f;
    f.a = 11;
    f.b = 22;
    ASSERT(11, p->a);
    ASSERT(22, (int)p->b);
    ASSERT(16, sizeof(struct Forward));
    EQ(ForwardBefore, ForwardAfter);
    EQ(ForwardBefore, struct Forward);
  }
  {
    struct Node {
      struct Node *next;
      long inner;
    };
    struct Node a, b;
    a.next = 0;
    a.inner = 5;
    b.next = &a;
    b.inner = 7;
    ASSERT(5, (int)b.next->inner);
    ASSERT(16, sizeof(struct Node));
    EQ(typeof(b.next), typeof(&a));
    NE(typeof(b.next), OuterNode *);
  }
  {
    struct Node n;
    n.value = 9;
    n.next = 0;
    ASSERT(9, n.value);
    EQ(OuterNode *, typeof(&n));
  }
  {
    struct Shadow;
    struct Shadow *p;
    struct Shadow {
      long x;
      long y;
    };
    struct Shadow v;
    v.x = 3;
    v.y = 4;
    p = &v;
    ASSERT(16, sizeof(struct Shadow));
    ASSERT(1, sizeof(OuterShadow));
    EQ(typeof(p), struct Shadow *);
    NE(typeof(p), OuterShadow *);
  }
  {
    EQ(typeof(anon_a), typeof(anon_a));
    EQ(typeof(anon_same1), typeof(anon_same2));
    NE(typeof(anon_a), typeof(anon_b));
    EQ(AnonT1, AnonT1);
    NE(AnonT1, AnonT2);
    ASSERT(16, sizeof(AnonT1));
  }
  {
    enum Color c = COLOR_RED;
    ASSERT(1, (int)c);
    ASSERT(4, sizeof(enum Color));
    EQ(enum Color, typeof(c));
    EQ(E1, E1);
    NE(E1, E2);
    NE(enum Color, E1);
    {
      enum Color { COLOR_INNER = 9 };
      enum Color inner = COLOR_INNER;
      ASSERT(9, (int)inner);
      ASSERT(4, sizeof(enum Color));
      NE(enum Color, OuterColor);
    }
  }
  {
    union ForwardUnion u;
    u.value = 12;
    ASSERT(12, (int)u.value);
    ASSERT(8, sizeof(union ForwardUnion));
    EQ(ForwardUnionBefore, ForwardUnionAfter);
    EQ(typeof(u.next), union ForwardUnion *);
    EQ(union U1, union U1);
    NE(union U1, union U2);
  }
  {
    ASSERT(2, flex_a.len);
    ASSERT(10, flex_a.data[0]);
    ASSERT(20, flex_a.data[1]);
    ASSERT(3, flex_b.len);
    ASSERT(3, flex_b.data[2]);
    ASSERT(4, sizeof(struct Flex));
    EQ(typeof(flex_a), struct Flex);
    EQ(typeof(flex_b), struct Flex);
    EQ(typeof(flex_a), typeof(flex_b));
  }
  printf("OK\n");
  return 0;
}
