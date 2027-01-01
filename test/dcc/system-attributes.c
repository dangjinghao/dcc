#ifdef DCC_TEST_USER_ATTRIBUTE
#define __attribute__(args) __attribute(args)
#endif

#include <stdio.h>
#include <sys/epoll.h>
#include <stddef.h>

#if defined(DCC_TEST_USER_ATTRIBUTE) && !defined(__attribute__)
#error "user __attribute__ macro was not restored"
#endif

#if defined(__dcc__) && defined(__TINYC__)
#error "__TINYC__ must not be defined for dcc"
#endif

_Static_assert(sizeof(struct epoll_event) == 12, "epoll_event size");
_Static_assert(_Alignof(struct epoll_event) == 1, "epoll_event alignment");

struct __attribute__((packed)) Packed {
  char c;
  int i;
};

struct Normal {
  char c;
  int i;
};

_Static_assert(sizeof(struct Packed) == 5, "packed struct size");
_Static_assert(_Alignof(struct Packed) == 1, "packed struct alignment");
_Static_assert(sizeof(struct Normal) == 8, "normal struct size");
_Static_assert(_Alignof(struct Normal) == 4, "normal struct alignment");

int main(void) {
  if (offsetof(struct epoll_event, data) != 4)
    return 1;
  if (offsetof(struct Packed, i) != 1)
    return 2;
  if (offsetof(struct Normal, i) != 4)
    return 3;
  return 0;
}
