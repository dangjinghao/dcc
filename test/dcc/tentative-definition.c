#include "test.h"

int zero;
int zero;
int late_init;
int late_init = 5;
int early_init = 6;
int early_init;
extern int extern_init = 7;
extern int extern_init;
int extern_late;
extern int extern_late = 8;

int one_element[];
int known_after[];
int known_after[2];
int keep_type[4];
extern int keep_type[];
static int internal_zero;
static int internal_zero;
static int internal_known[2];
static int internal_known[];
static int internal_late[];
static int internal_late[3];
static const char doc[];
static const char *doc_ptr = doc;
static const char doc[] = "CPython";

int main() {
  ASSERT(0, zero);
  ASSERT(5, late_init);
  ASSERT(6, early_init);
  ASSERT(7, extern_init);
  ASSERT(8, extern_late);
  ASSERT(0, one_element[0]);
  ASSERT(8, sizeof(known_after));
  ASSERT(16, sizeof(keep_type));
  ASSERT(8, sizeof(internal_known));
  ASSERT(12, sizeof(internal_late));
  ASSERT(0, internal_late[0]);
  ASSERT(8, sizeof(doc));
  ASSERT(0, strcmp(doc_ptr, "CPython"));
  ASSERT(1, doc_ptr == doc);
  ASSERT(0, internal_zero);
  printf("OK\n");
  return 0;
}
