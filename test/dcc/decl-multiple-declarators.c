#include "test.h"

typedef long word, *word_ptr;

int ga = 3, gb = sizeof ga, gc = 5;
int garr[] = {1, 2, 3}, glen = sizeof garr;
word gw = 7, gwords = sizeof gw;
int gv = 11, *gp = &gv;

int main(void) {
  int a = 4, b = sizeof a, c = a + 1;
  int arr[] = {2, 4, 6}, n = sizeof arr;
  static int sa = 9, sb = sizeof sa;
  struct Pair {
    int x, y;
  } p = {1, 2}, q = {3, 4};
  ASSERT(3, ga);
  ASSERT(4, gb);
  ASSERT(5, gc);
  ASSERT(3, glen / (int)sizeof(int));
  ASSERT(8, gwords);
  ASSERT(11, *gp);
  ASSERT(4, a);
  ASSERT(4, b);
  ASSERT(5, c);
  ASSERT(12, n);
  ASSERT(9, sa);
  ASSERT(4, sb);
  ASSERT(1, p.x);
  ASSERT(2, p.y);
  ASSERT(3, q.x);
  ASSERT(4, q.y);
  printf("OK\n");
  return 0;
}
