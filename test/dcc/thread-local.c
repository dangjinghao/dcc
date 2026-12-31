#include "test.h"
#include <pthread.h>

_Thread_local int file_tls = 10;
static __thread int alias_tls = 30;
static int shared_static = 100;

static int read_file_tls_via_extern(void) {
  extern _Thread_local int file_tls;
  return file_tls;
}

static int step_local_tls(void) {
  static _Thread_local int initialized = 3;
  static _Thread_local int zeroed;
  int before = initialized * 100 + zeroed;
  initialized++;
  zeroed += 2;
  return before;
}

static void *worker(void *arg) {
  (void)arg;

  // A new thread gets fresh copies of file, alias and local static TLS.
  ASSERT(10, file_tls);
  ASSERT(10, read_file_tls_via_extern());
  ASSERT(30, alias_tls);
  ASSERT(300, step_local_tls());
  ASSERT(402, step_local_tls());
  ASSERT(100, shared_static);

  file_tls = 50;
  alias_tls = 60;
  shared_static = 200;

  ASSERT(50, read_file_tls_via_extern());
  ASSERT(60, alias_tls);
  return NULL;
}

int main(void) {
  ASSERT(10, file_tls);
  ASSERT(10, read_file_tls_via_extern());
  ASSERT(300, step_local_tls());
  ASSERT(402, step_local_tls());

  // Main changes its TLS before creating the child thread.
  file_tls = 21;
  alias_tls = 31;
  ASSERT(21, read_file_tls_via_extern());

  pthread_t thread;
  ASSERT(0, pthread_create(&thread, NULL, worker, NULL));
  ASSERT(0, pthread_join(thread, NULL));

  // Child changes stay in child TLS; main retains its values across calls.
  ASSERT(21, file_tls);
  ASSERT(21, read_file_tls_via_extern());
  ASSERT(31, alias_tls);
  ASSERT(504, step_local_tls());
  ASSERT(606, step_local_tls());
  ASSERT(200, shared_static);

  printf("OK\n");
  return 0;
}
