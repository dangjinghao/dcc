#include <stdio.h>
#include "abi.h"
#include "native-abi.h"

static int failed;

static void check_long(const char *what, long expected, long actual) {
  if (expected != actual) {
    fprintf(stderr, "%s: expected %ld, got %ld\n", what, expected, actual);
    failed = 1;
  }
}

static void check_double(const char *what, double expected, double actual) {
  if (expected != actual) {
    fprintf(stderr, "%s: expected %.17g, got %.17g\n", what, expected,
            actual);
    failed = 1;
  }
}

static int closure_calls;

static long caller_callback(int tag, struct Mixed value, double scale) {
  closure_calls++;
  check_long("closure.tag", 0x1234, tag);
  check_long("closure.value.i", 7, value.i);
  check_double("closure.value.d", 1.5, value.d);
  check_double("closure.scale", 2.25, scale);
  return (long)tag + value.i * 10 + (long)(value.d * 8) +
         (long)(scale * 4);
}

static void test_original_functions(void) {
  struct Mixed input = {7, 1.25};
  struct Mixed output = mixed_roundtrip(input, 6);
  check_long("mixed_roundtrip.i", 13, output.i);
  check_double("mixed_roundtrip.d", 4.25, output.d);

  struct Mixed spilled = {7, 1.5};
  check_long("mixed_gp_spill", 161,
             mixed_gp_spill(1, 2, 3, 4, 5, 6, spilled, 2.25));

  struct Large large = make_large(100, 7.5);
  check_long("make_large.a", 100, large.a);
  check_long("make_large.b", 101, large.b);
  check_long("make_large.c", 107, large.c);
  check_long("make_large.d", 115, large.d);

  check_double("vararg_mix", 12.5, vararg_mix(2, 0, 10L, 1, 2.5));

  struct Mixed value = {7, 1.5};
  closure_calls = 0;
  long result = call_closure(caller_callback, 0x1234, value, 2.25);
  check_long("closure.calls", 1, closure_calls);
  check_long("closure.result", 4751, result);
}

static void test_native_unions(void) {
  union NativeIntDouble id = {0};
  id.i = 1000;
  check_long("native_union.int_arg", 1000, native_union_int(id));
  union NativeIntDouble changed = native_union_roundtrip(id, 37);
  check_long("native_union.roundtrip", 1037, changed.i);
  check_long("native_union.by_value", 1000, id.i);

  id.d = 6.25;
  check_double("native_union.double_arg", 6.25, native_union_double(id));
  union NativeIntDouble made = native_union_make_double(-3.5);
  check_double("native_union.return_double", -3.5, made.d);

  union NativeFloats floats = {0};
  floats.f = 1.25f;
  check_double("native_floats.float_arg", 1.25,
               (double)native_floats_float(floats));
  union NativeFloats bumped = native_floats_bump(floats, 0.5f);
  check_double("native_floats.bump", 1.75, (double)bumped.f);
  floats.d = 9.5;
  check_double("native_floats.double_arg", 9.5,
               native_floats_double(floats));
  union NativeFloats made_f = native_floats_make_double(-4.25);
  check_double("native_floats.make_double", -4.25, made_f.d);
}

static void test_native_bitfields(void) {
  struct NativeBitDouble input = {-7, 85, 6.25};
  struct NativeBitDouble output = native_bitdouble_bump(input, 3);
  check_long("native_bitdouble.s", -4, output.s);
  check_long("native_bitdouble.u", 88, output.u);
  check_double("native_bitdouble.d", 7.0, output.d);
  check_long("native_bitdouble.by_value", -7, input.s);
  check_long("native_bitdouble.sum", -3092, native_bitdouble_sum(output));
}

static void test_native_register_spill(void) {
  struct Mixed value = {7, 1.5};
  check_long("native_fp_spill", 334,
             native_fp_spill(1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, value,
                             5));
}

static void test_native_varargs(void) {
  union NativeIntDouble id = {0};
  id.d = 6.25;
  union NativeFloats ff = {0};
  ff.d = 2.25;
  struct NativeBitDouble bd = {-3, 77, 4.25};
  struct Mixed mix = {19, 5.5};
  double expected = 7 * 1000000.0 + 6.25 * 10000.0 + 2.25 * 1000.0 +
                    -3 * 100.0 + 77 * 10.0 + 4.25 * 5.0 + 19 * 2.5 + 5.5 +
                    11 * 0.25 + 1.25 * 0.125;
  check_double("native_va.mixed", expected,
               native_va_mixed(7, id, ff, bd, mix, 11, 1.25));

  struct NativeBitDouble spilled = {-6, 100, 7.25};
  double gp_total = 1.0 * 1 + 2.0 * 2 + 3.0 * 3 + 4.0 * 4 + 5.0 * 5;
  expected = 9 * 100000.0 + gp_total * 100.0 + -6 * 10.0 + 100 +
             7.25 * 20.0 + 12.5 * 40.0;
  check_double("native_va.gp_spill", expected,
               native_va_gp_spill(9, 1, 2, 3, 4, 5, spilled, 12.5));

  struct Mixed sm = {17, 2.5};
  union NativeFloats sf = {0};
  sf.d = 3.75;
  double fp_total = 1.0 * 1 + 2.0 * 2 + 3.0 * 3 + 4.0 * 4 + 5.0 * 5 +
                    6.0 * 6 + 7.0 * 7 + 8.0 * 8;
  expected = 4 * 100000.0 + fp_total * 10.0 + 17 * 0.5 + 2.5 * 0.25 +
             3.75 * 0.125 + 23 * 1000.0;
  check_double("native_va.fp_spill", expected,
               native_va_fp_spill(4, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0,
                                  sm, sf, 23L));
}

int main(void) {
  test_original_functions();
  test_native_unions();
  test_native_bitfields();
  test_native_register_spill();
  test_native_varargs();
  if (failed)
    return 1;
  printf("native-abi: OK\n");
  return 0;
}
