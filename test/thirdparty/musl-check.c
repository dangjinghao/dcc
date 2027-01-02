#include <stdlib.h>
#include <string.h>

int printf(const char *, ...);

static int bsearch_calls;

static void check(int ok, const char *name) {
  if (!ok) {
    printf("FAIL: %s\n", name);
    exit(1);
  }
}

static int compare_int(const void *a, const void *b) {
  int x = *(const int *)a;
  int y = *(const int *)b;

  bsearch_calls++;
  return (x > y) - (x < y);
}

static void test_bsearch(void) {
  int values[] = {-4, 0, 2, 5, 9, 13};
  int key = 5;
  int missing = 6;
  void *p;

  bsearch_calls = 0;
  p = bsearch(&key, values, 6, sizeof(values[0]), compare_int);
  check(p != NULL, "bsearch: found");
  check(*(const int *)p == 5, "bsearch: value");
  check(bsearch_calls > 0, "bsearch: comparator called");

  bsearch_calls = 0;
  p = bsearch(&missing, values, 6, sizeof(values[0]), compare_int);
  check(p == NULL, "bsearch: missing");
  check(bsearch_calls > 0, "bsearch: missing comparator called");
}

static void test_div(void) {
  int pos = 17;
  int neg = -17;
  int den = 5;
  int zero = 0;
  div_t r;

  r = div(pos, den);
  check(r.quot == 3 && r.rem == 2, "div: positive");
  r = div(neg, den);
  check(r.quot == -3 && r.rem == -2, "div: negative");
  r = div(zero, den);
  check(r.quot == 0 && r.rem == 0, "div: zero");
}

static void test_atoi(void) {
  char decimal[] = "12345";
  char signed_ws[] = " \t\n-42abc";
  char plus[] = "+17";
  char junk[] = "no digits";
  char zero[] = "0";

  check(atoi(decimal) == 12345, "atoi: decimal");
  check(atoi(signed_ws) == -42, "atoi: whitespace sign");
  check(atoi(plus) == 17, "atoi: plus");
  check(atoi(junk) == 0, "atoi: junk");
  check(atoi(zero) == 0, "atoi: zero");
}

static void test_strspn(void) {
  char text[] = "aabbccdd";
  char abc[] = "abc";
  char xyz[] = "xyz";
  char none[] = "";
  char all[] = "cabbage";
  char letters[] = "abcdefg";

  check(strspn(text, abc) == 6, "strspn: prefix");
  check(strspn(text, xyz) == 0, "strspn: no match");
  check(strspn(text, none) == 0, "strspn: empty set");
  check(strspn(all, letters) == 7, "strspn: all");
}

static void test_strcspn(void) {
  char text[] = "hello world";
  char ow[] = "ow";
  char absent[] = "xyz";
  char h[] = "h";
  char none[] = "";

  check(strcspn(text, ow) == 4, "strcspn: first match");
  check(strcspn(text, absent) == 11, "strcspn: no match");
  check(strcspn(text, h) == 0, "strcspn: match at start");
  check(strcspn(text, none) == 11, "strcspn: empty set");
}

static void test_strstr(void) {
  char haystack[] = "hello world";
  char needle[] = "world";
  char absent[] = "worlds";
  char empty[] = "";
  char overlap_hay[] = "aaaab";
  char overlap_needle[] = "aab";
  const char *p;

  p = strstr(haystack, needle);
  check(p == haystack + 6, "strstr: found");
  check(p != NULL && p[0] == 'w' && p[4] == 'd' && p[5] == '\0',
        "strstr: result");
  p = strstr(haystack, absent);
  check(p == NULL, "strstr: missing");
  p = strstr(haystack, empty);
  check(p == haystack, "strstr: empty needle");
  p = strstr(overlap_hay, overlap_needle);
  check(p == overlap_hay + 2, "strstr: overlap");
}

static void test_memcmp(void) {
  unsigned char a[] = {0, 1, 2, 3};
  unsigned char b[] = {0, 1, 2, 3};
  unsigned char c[] = {0, 1, 2, 4};
  unsigned char high[] = {0x80};
  unsigned char low[] = {0x7f};
  // Keep a real library call even when fixed-size comparisons are inlined.
  volatile size_t len = sizeof(a);

  check(memcmp(a, b, 4) == 0, "memcmp: equal");
  check(memcmp(a, c, 3) == 0, "memcmp: equal prefix");
  check(memcmp(a, c, len) < 0, "memcmp: less");
  check(memcmp(c, a, 4) > 0, "memcmp: greater");
  check(memcmp(high, low, 1) > 0, "memcmp: unsigned bytes");
}

static void test_strlen(void) {
  char hello[] = "hello";
  char empty[] = "";
  char cut[] = {'a', 'b', '\0', 'c'};

  check(strlen(hello) == 5, "strlen: hello");
  check(strlen(empty) == 0, "strlen: empty");
  check(strlen(cut) == 2, "strlen: stops at nul");
}

int main(void) {
  test_bsearch();
  test_div();
  test_atoi();
  test_strspn();
  test_strcspn();
  test_strstr();
  test_memcmp();
  test_strlen();
  return 0;
}
