#include "test.h"

void prototype_only(struct Proto { int x; } *p, enum { PROTO_ONLY = 1 } e);
struct Proto { long y; };
int PROTO_ONLY = 3;

int use_param_tags(struct Local { int x; } *p, enum { LOCAL_BIAS = 5 } bias) {
  struct Local local = {7};
  int value = p ? p->x : 4;
  return value + local.x + LOCAL_BIAS + (int)bias + (int)sizeof(struct Local);
}

struct Local { char c; };
int LOCAL_BIAS = 4;

int main(void) {
  struct Proto proto = {9};
  struct Local outer = {'A'};
  ASSERT(8, (int)sizeof(struct Proto));
  ASSERT(9, (int)proto.y);
  ASSERT(65, outer.c);
  ASSERT(4, LOCAL_BIAS);
  ASSERT(22, use_param_tags(0, 2));
  printf("OK\n");
  return 0;
}
