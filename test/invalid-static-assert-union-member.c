// expected-error: static assertion failed: union failure
union U {
  _Static_assert(sizeof(long) != 8, "union failure");
  long x;
};
