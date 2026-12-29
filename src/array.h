#ifndef DCC_ARRAY_H
#define DCC_ARRAY_H
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>

// Grow `data` if it has no room for one more element. `cap` is updated only
// after a successful allocation.
static inline void *array_grow(void *data, int len, int *cap, int initial,
                               size_t elem_size) {
  if (len < *cap)
    return data;

  int new_cap = *cap;
  if (new_cap) {
    if (new_cap > INT_MAX / 2)
      error("array too large");
    new_cap *= 2;
  } else {
    new_cap = initial;
  }
  if (new_cap <= 0 || (size_t)new_cap > SIZE_MAX / elem_size)
    error("array too large");

  void *new_data = realloc(data, (size_t)new_cap * elem_size);
  if (!new_data)
    error("out of memory");
  *cap = new_cap;
  return new_data;
}

#define ARRAY_DEFINE(NAME, T, PUSH, INITIAL_CAP)                               \
  typedef struct {                                                             \
    T *data;                                                                   \
    int len;                                                                   \
    int cap;                                                                   \
  } NAME;                                                                      \
  static inline T *PUSH(NAME *arr, T val) {                                    \
    arr->data = (typeof(arr->data))array_grow(arr->data, arr->len, &arr->cap,  \
                                              INITIAL_CAP, sizeof(T));         \
    arr->data[arr->len] = val;                                                 \
    return &arr->data[arr->len++];                                             \
  }

#define array_for_index(arr, i)                                                \
  for (int i = 0, dcc_array_len_ = (arr)->len; i < dcc_array_len_; i++)

#endif
