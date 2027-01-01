#include <stdio.h>

#define ATTR_ALIAS packed
#define BUILTIN_ALIAS __builtin_clz

#if !__has_attribute(packed) || !__has_attribute(__packed__) || \
    !__has_attribute(aligned) || !__has_attribute(__aligned__) || \
    !__has_attribute(ATTR_ALIAS)
#error "supported or aliased attribute missing"
#elif __has_attribute(unused) || __has_attribute(format)
#error "unsupported attribute reported supported"
#elif __has_attribute(__dcc_unknown__)
#error "unknown attribute reported supported"
#endif

#if !__has_builtin(__builtin_expect) || !__has_builtin(__builtin_clz) || \
    !__has_builtin(__builtin_va_arg) || !__has_builtin(__builtin_atomic_load) || \
    !__has_builtin(__builtin_frame_address)
#error "missing builtin probe"
#elif __has_builtin(__builtin_popcount) || __has_builtin(BUILTIN_ALIAS)
#error "unsupported or unexpanded builtin reported supported"
#elif __has_builtin(__builtin_unknown__)
#error "unknown builtin reported supported"
#endif

_Static_assert(__has_attribute(__dcc_unknown__) == 0, "unknown attr");
_Static_assert(__has_builtin(__builtin_unknown__) == 0, "unknown builtin");

struct __attribute__((packed)) Packed { char c; int i; };
_Static_assert(sizeof(struct Packed) == 5, "packed size");

int main(void) {
  struct Packed p = {'x', 7};
  int n = __builtin_clz(1u);
  printf("%d %d\n", p.i, n);
  return (p.i == 7 && n == 31) ? 0 : 1;
}
