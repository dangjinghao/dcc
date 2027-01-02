#include <ffi.h>
#include <stdio.h>
#include "abi.h"

static ffi_type *mixed_elements[] = {
    &ffi_type_sint32,
    &ffi_type_double,
    NULL,
};
static ffi_type mixed_type = {
    .type = FFI_TYPE_STRUCT,
    .elements = mixed_elements,
};

static ffi_type *large_elements[] = {
    &ffi_type_sint64,
    &ffi_type_sint64,
    &ffi_type_sint64,
    &ffi_type_sint64,
    NULL,
};
static ffi_type large_type = {
    .type = FFI_TYPE_STRUCT,
    .elements = large_elements,
};

static int failed;

static void check_int(const char *what, long expected, long actual) {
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

static void test_mixed_roundtrip(void) {
  struct Mixed in = {7, 1.25};
  struct Mixed out = {0, 0};
  long bias = 6;
  ffi_type *types[] = {&mixed_type, &ffi_type_sint64};
  void *values[] = {&in, &bias};
  ffi_cif cif;

  if (ffi_prep_cif(&cif, FFI_DEFAULT_ABI, 2, &mixed_type, types) != FFI_OK) {
    fprintf(stderr, "mixed_roundtrip: ffi_prep_cif failed\n");
    failed = 1;
    return;
  }
  ffi_call(&cif, FFI_FN(mixed_roundtrip), &out, values);
  check_int("mixed_roundtrip.i", 13, out.i);
  check_double("mixed_roundtrip.d", 4.25, out.d);
}

static void test_mixed_gp_spill(void) {
  long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6;
  struct Mixed in = {7, 1.5};
  double tail = 2.25;
  long result = 0;
  ffi_type *types[] = {
      &ffi_type_sint64, &ffi_type_sint64, &ffi_type_sint64, &ffi_type_sint64,
      &ffi_type_sint64, &ffi_type_sint64, &mixed_type,      &ffi_type_double,
  };
  void *values[] = {&a, &b, &c, &d, &e, &f, &in, &tail};
  ffi_cif cif;

  if (ffi_prep_cif(&cif, FFI_DEFAULT_ABI, 8, &ffi_type_sint64, types) !=
      FFI_OK) {
    fprintf(stderr, "mixed_gp_spill: ffi_prep_cif failed\n");
    failed = 1;
    return;
  }
  ffi_call(&cif, FFI_FN(mixed_gp_spill), &result, values);
  check_int("mixed_gp_spill", 161, result);
}

static void test_large_sret(void) {
  long base = 100;
  double scale = 7.5;
  struct Large out = {0, 0, 0, 0};
  ffi_type *types[] = {&ffi_type_sint64, &ffi_type_double};
  void *values[] = {&base, &scale};
  ffi_cif cif;

  if (ffi_prep_cif(&cif, FFI_DEFAULT_ABI, 2, &large_type, types) != FFI_OK) {
    fprintf(stderr, "make_large: ffi_prep_cif failed\n");
    failed = 1;
    return;
  }
  ffi_call(&cif, FFI_FN(make_large), &out, values);
  check_int("make_large.a", 100, out.a);
  check_int("make_large.b", 101, out.b);
  check_int("make_large.c", 107, out.c);
  check_int("make_large.d", 115, out.d);
}

static void test_varargs(void) {
  int pairs = 2;
  int kind_int = 0;
  long value_int = 10;
  int kind_double = 1;
  double value_double = 2.5;
  double result = 0;
  ffi_type *types[] = {
      &ffi_type_sint32, &ffi_type_sint32, &ffi_type_sint64,
      &ffi_type_sint32, &ffi_type_double,
  };
  void *values[] = {
      &pairs, &kind_int, &value_int, &kind_double, &value_double,
  };
  ffi_cif cif;

  if (ffi_prep_cif_var(&cif, FFI_DEFAULT_ABI, 1, 5, &ffi_type_double,
                       types) != FFI_OK) {
    fprintf(stderr, "vararg_mix: ffi_prep_cif_var failed\n");
    failed = 1;
    return;
  }
  ffi_call(&cif, FFI_FN(vararg_mix), &result, values);
  check_double("vararg_mix", 12.5, result);
}

static int closure_called;

static void closure_callback(ffi_cif *cif, void *ret, void **args,
                             void *user_data) {
  (void)cif;
  (void)user_data;
  int tag = *(int *)args[0];
  struct Mixed *value = (struct Mixed *)args[1];
  double scale = *(double *)args[2];

  closure_called++;
  check_int("closure.tag", 0x1234, tag);
  check_int("closure.value.i", 7, value->i);
  check_double("closure.value.d", 1.5, value->d);
  check_double("closure.scale", 2.25, scale);
  *(long *)ret =
      (long)tag + value->i * 10 + (long)(value->d * 8) + (long)(scale * 4);
}

static void test_closure(void) {
  ffi_cif cif;
  ffi_type *types[] = {&ffi_type_sint32, &mixed_type, &ffi_type_double};
  void *code = NULL;
  ffi_closure *closure;
  struct Mixed value = {7, 1.5};
  long result;

  if (ffi_prep_cif(&cif, FFI_DEFAULT_ABI, 3, &ffi_type_sint64, types) !=
      FFI_OK) {
    fprintf(stderr, "closure: ffi_prep_cif failed\n");
    failed = 1;
    return;
  }
  closure = ffi_closure_alloc(sizeof(ffi_closure), &code);
  if (!closure || !code) {
    fprintf(stderr, "closure: ffi_closure_alloc failed\n");
    failed = 1;
    return;
  }
  if (ffi_prep_closure_loc(closure, &cif, closure_callback, NULL, code) !=
      FFI_OK) {
    fprintf(stderr, "closure: ffi_prep_closure_loc failed\n");
    ffi_closure_free(closure);
    failed = 1;
    return;
  }
  closure_called = 0;
  result = call_closure((closure_fn)code, 0x1234, value, 2.25);
  check_int("closure.called", 1, closure_called);
  check_int("closure.result", 4751, result);
  ffi_closure_free(closure);
}

int main(void) {
  test_mixed_roundtrip();
  test_mixed_gp_spill();
  test_large_sret();
  test_varargs();
  test_closure();
  return failed ? 1 : 0;
}
