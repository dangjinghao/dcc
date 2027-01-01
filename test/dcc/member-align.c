#include "test.h"

struct Postfix {
  char c;
  int a __attribute__((aligned(16)));
  int b;
};

struct Merged {
  char c;
  __attribute__((aligned(8))) int p, q __attribute__((aligned(32))), r;
};

struct MemberPacked {
  char c;
  int x __attribute__((packed));
  char d;
  int y;
};

struct __attribute__((packed)) PackedMember {
  char c;
  int x;
};

struct __attribute__((packed)) PackedAligned {
  char c;
  int x __attribute__((aligned(2)));
};

struct TrailingPacked {
  char c;
  int x __attribute__((aligned(2)));
} __attribute__((packed));

union AlignedUnion {
  char c;
  int x __attribute__((aligned(16)));
  short y;
};

struct __attribute__((aligned(32))) RecordAligned {
  char c;
  int x __attribute__((aligned(4)));
};

int main(void) {
  struct Postfix s = {0};
  ASSERT(32, sizeof(struct Postfix));
  ASSERT(16, _Alignof(struct Postfix));
  ASSERT(16, (int)((char *)&s.a - (char *)&s));
  ASSERT(20, (int)((char *)&s.b - (char *)&s));
  ASSERT(16, __alignof__(s.a));
  ASSERT(4, __alignof__(s.b));

  struct Merged m = {0};
  ASSERT(64, sizeof(struct Merged));
  ASSERT(32, _Alignof(struct Merged));
  ASSERT(8, (int)((char *)&m.p - (char *)&m));
  ASSERT(32, (int)((char *)&m.q - (char *)&m));
  ASSERT(40, (int)((char *)&m.r - (char *)&m));
  ASSERT(8, __alignof__(m.p));
  ASSERT(32, __alignof__(m.q));
  ASSERT(8, __alignof__(m.r));

  struct MemberPacked mp = {0};
  ASSERT(12, sizeof(struct MemberPacked));
  ASSERT(4, _Alignof(struct MemberPacked));
  ASSERT(1, (int)((char *)&mp.x - (char *)&mp));
  ASSERT(8, (int)((char *)&mp.y - (char *)&mp));
  ASSERT(1, __alignof__(mp.x));
  ASSERT(4, __alignof__(mp.y));

  struct PackedMember pm = {0};
  ASSERT(5, sizeof(struct PackedMember));
  ASSERT(1, _Alignof(struct PackedMember));
  ASSERT(1, (int)((char *)&pm.x - (char *)&pm));
  ASSERT(1, __alignof__(pm.x));

  struct PackedAligned pa = {0};
  ASSERT(6, sizeof(struct PackedAligned));
  ASSERT(2, _Alignof(struct PackedAligned));
  ASSERT(2, (int)((char *)&pa.x - (char *)&pa));
  ASSERT(2, __alignof__(pa.x));

  struct TrailingPacked tp = {0};
  ASSERT(6, sizeof(struct TrailingPacked));
  ASSERT(2, _Alignof(struct TrailingPacked));
  ASSERT(2, (int)((char *)&tp.x - (char *)&tp));
  ASSERT(2, __alignof__(tp.x));

  union AlignedUnion u = {0};
  ASSERT(16, sizeof(union AlignedUnion));
  ASSERT(16, _Alignof(union AlignedUnion));
  ASSERT(0, (int)((char *)&u.x - (char *)&u));
  ASSERT(0, (int)((char *)&u.y - (char *)&u));
  ASSERT(16, __alignof__(u.x));
  ASSERT(2, __alignof__(u.y));

  struct RecordAligned ra = {0};
  ASSERT(32, sizeof(struct RecordAligned));
  ASSERT(32, _Alignof(struct RecordAligned));
  ASSERT(4, (int)((char *)&ra.x - (char *)&ra));
  ASSERT(4, __alignof__(ra.x));
  ASSERT(4, _Alignof(int));

  printf("OK\n");
  return 0;
}
