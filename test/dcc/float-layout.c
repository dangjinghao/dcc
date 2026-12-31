#include <float.h>
#include <stddef.h>

_Static_assert(__SIZEOF_LONG_DOUBLE__ == 16, "__SIZEOF_LONG_DOUBLE__");
_Static_assert(sizeof(float) == 4, "sizeof(float)");
_Static_assert(sizeof(double) == 8, "sizeof(double)");
_Static_assert(sizeof(long double) == 16, "sizeof(long double)");
_Static_assert(_Alignof(float) == 4, "alignof(float)");
_Static_assert(_Alignof(double) == 8, "alignof(double)");
_Static_assert(_Alignof(long double) == 16, "alignof(long double)");

_Static_assert(FLT_RADIX == 2 && FLT_EVAL_METHOD == 0, "float model");
_Static_assert(FLT_MANT_DIG == 24 && DBL_MANT_DIG == 53 && LDBL_MANT_DIG == 64,
               "mantissa digits");
_Static_assert(FLT_DIG == 6 && DBL_DIG == 15 && LDBL_DIG == 18, "digits");
_Static_assert(DECIMAL_DIG == 21, "DECIMAL_DIG");
_Static_assert(FLT_MIN_EXP == -125 && DBL_MIN_EXP == -1021 && LDBL_MIN_EXP == -16381,
               "min exponents");
_Static_assert(FLT_MAX_EXP == 128 && DBL_MAX_EXP == 1024 && LDBL_MAX_EXP == 16384,
               "max exponents");
_Static_assert(FLT_MIN_10_EXP == -37 && DBL_MIN_10_EXP == -307 &&
               LDBL_MIN_10_EXP == -4931, "min decimal exponents");
_Static_assert(FLT_MAX_10_EXP == 38 && DBL_MAX_10_EXP == 308 &&
               LDBL_MAX_10_EXP == 4932, "max decimal exponents");
_Static_assert(sizeof(max_align_t) == 32, "sizeof(max_align_t)");
_Static_assert(_Alignof(max_align_t) == _Alignof(long double), "max_align_t alignment");

#define IS_FLOAT(x) _Generic((x), float: 1, default: 0)
#define IS_DOUBLE(x) _Generic((x), double: 1, default: 0)
#define IS_LDBL(x) _Generic((x), long double: 1, default: 0)
_Static_assert(IS_FLOAT(FLT_EPSILON) && IS_FLOAT(FLT_MAX) &&
               IS_FLOAT(FLT_MIN) && IS_FLOAT(FLT_TRUE_MIN), "FLT types");
_Static_assert(IS_DOUBLE(DBL_EPSILON) && IS_DOUBLE(DBL_MAX) &&
               IS_DOUBLE(DBL_MIN) && IS_DOUBLE(DBL_TRUE_MIN), "DBL types");
_Static_assert(IS_LDBL(LDBL_EPSILON) && IS_LDBL(LDBL_MAX) &&
               IS_LDBL(LDBL_MIN) && IS_LDBL(LDBL_TRUE_MIN), "LDBL types");

int main(void) {
  struct { char pad; max_align_t obj; } s;
  if ((char *)&s.obj - (char *)&s != 16 || (unsigned long)&s.obj % 16 != 0)
    return 1;

  if (!(1.0f + FLT_EPSILON != 1.0f && 1.0f + FLT_EPSILON / 2.0f == 1.0f))
    return 2;
  if (!(1.0 + DBL_EPSILON != 1.0 && 1.0 + DBL_EPSILON / 2.0 == 1.0))
    return 3;
  if (!(1.0L + LDBL_EPSILON != 1.0L && 1.0L + LDBL_EPSILON / 2.0L == 1.0L))
    return 4;

  if (!(FLT_TRUE_MIN > 0.0f && FLT_TRUE_MIN < FLT_MIN && FLT_MIN < FLT_MAX &&
        FLT_TRUE_MIN * 2.0f > FLT_TRUE_MIN))
    return 5;
  if (!(DBL_TRUE_MIN > 0.0 && DBL_TRUE_MIN < DBL_MIN && DBL_MIN < DBL_MAX &&
        DBL_TRUE_MIN * 2.0 > DBL_TRUE_MIN))
    return 6;
  if (!(LDBL_TRUE_MIN > 0.0L && LDBL_TRUE_MIN < LDBL_MIN && LDBL_MIN < LDBL_MAX &&
        LDBL_TRUE_MIN * 2.0L > LDBL_TRUE_MIN &&
        LDBL_TRUE_MIN == LDBL_MIN * LDBL_EPSILON &&
        LDBL_MAX == 0x1.fffffffffffffffep+16383L))
    return 7;

  return 0;
}
