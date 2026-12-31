// expected-error: invalid memory order
int f(void) {
  __builtin_atomic_thread_fence(6);
  return 0;
}
