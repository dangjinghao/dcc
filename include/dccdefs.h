// Feature probes: __DCC_ whitelist only, never forwarded to the host cpp.
// Known entries expand to "~, 1"; the probe helper keeps the second item and
// supplies 0 so unknown identifiers still preprocess to the literal 0.
#define __DCC_PROBE_SECOND(_0, _1, ...) _1
#define __DCC_PROBE(_x) __DCC_PROBE_SECOND(_x, 0, 0)

// aligned is not reported yet: bare aligned is ignored on record definitions
// and typedefs.
#define __DCC_ATTR_packed ~, 1
#define __DCC_ATTR_visibility ~, 1
#define __DCC_ATTR_noreturn ~, 1
#define __DCC_ATTR_always_inline ~, 1
#define __DCC_ATTR_noinline ~, 1
#define __DCC_ATTR___packed__ ~, 1
#define __DCC_ATTR___visibility__ ~, 1
#define __DCC_ATTR___noreturn__ ~, 1
#define __DCC_ATTR___always_inline__ ~, 1
#define __DCC_ATTR___noinline__ ~, 1

// Attributes expand macro arguments before pasting, as Clang does.
#define __has_attribute(x) __DCC_HAS_ATTRIBUTE(x)
#define __DCC_HAS_ATTRIBUTE(x) __DCC_PROBE(__DCC_ATTR_##x)

#define __DCC_BUILTIN___builtin_types_compatible_p ~, 1
#define __DCC_BUILTIN___builtin_alloca ~, 1
#define __DCC_BUILTIN___builtin_va_arg ~, 1
#define __DCC_BUILTIN___builtin_va_start ~, 1
#define __DCC_BUILTIN___builtin_va_end ~, 1
#define __DCC_BUILTIN___builtin_va_copy ~, 1
#define __DCC_BUILTIN___builtin_compare_and_swap ~, 1
#define __DCC_BUILTIN___builtin_atomic_compare_exchange_weak ~, 1
#define __DCC_BUILTIN___builtin_atomic_compare_exchange_strong ~, 1
#define __DCC_BUILTIN___builtin_atomic_thread_fence ~, 1
#define __DCC_BUILTIN___builtin_atomic_signal_fence ~, 1
#define __DCC_BUILTIN___builtin_atomic_exchange ~, 1
#define __DCC_BUILTIN___builtin_atomic_is_lock_free ~, 1
#define __DCC_BUILTIN___builtin_atomic_load ~, 1
#define __DCC_BUILTIN___builtin_atomic_store ~, 1
#define __DCC_BUILTIN___builtin_atomic_fetch_add ~, 1
#define __DCC_BUILTIN___builtin_atomic_fetch_sub ~, 1
#define __DCC_BUILTIN___builtin_atomic_fetch_and ~, 1
#define __DCC_BUILTIN___builtin_atomic_fetch_or ~, 1
#define __DCC_BUILTIN___builtin_atomic_fetch_xor ~, 1
#define __DCC_BUILTIN___builtin_frame_address ~, 1
#define __DCC_BUILTIN___builtin_expect ~, 1
#define __DCC_BUILTIN___builtin_clz ~, 1
#define __DCC_BUILTIN___builtin_ctz ~, 1
#define __DCC_BUILTIN___builtin_clzl ~, 1
#define __DCC_BUILTIN___builtin_ctzl ~, 1
#define __DCC_BUILTIN___builtin_clzll ~, 1
#define __DCC_BUILTIN___builtin_ctzll ~, 1

// Builtins paste the raw token directly, without expanding argument macros.
#define __has_builtin(x) __DCC_PROBE(__DCC_BUILTIN_##x)

#define __has_c_attribute(x) 0
#define __has_cpp_attribute(x) 0
#define __has_include(x) 0
#define __has_include_next(x) 0
#define __has_embed(x) 0
#define __has_feature(x) 0
#define __has_extension(x) 0
#define _LP64 1
#define __C99_MACRO_WITH_VA_ARGS 1
#define __ELF__ 1
#define __LP64__ 1
#define __SIZEOF_DOUBLE__ 8
#define __SIZEOF_FLOAT__ 4
#define __SIZEOF_INT__ 4
#define __SIZEOF_LONG_DOUBLE__ 16
#define __SIZEOF_LONG_LONG__ 8
#define __SIZEOF_LONG__ 8
#define __SIZEOF_POINTER__ 8
#define __SIZEOF_PTRDIFF_T__ 8
#define __SIZEOF_SHORT__ 2
#define __SIZEOF_SIZE_T__ 8
#define __SIZE_TYPE__ unsigned long
#define __STDC_HOSTED__ 1
#define __STDC_NO_COMPLEX__ 1
#define __STDC_UTF_16__ 1
#define __STDC_UTF_32__ 1
#define __STDC_VERSION__ 201112L
#define __STDC_NO_VLA__ 1
#define __STDC__ 1
#define __USER_LABEL_PREFIX__
#define __amd64 1
#define __amd64__ 1
#define __gnu_linux__ 1
#define __CHAR_BIT__ 8
#define __SCHAR_MAX__ 127
#define __SHRT_MAX__ 32767
#define __INT_MAX__ 2147483647
#define __LONG_MAX__ 9223372036854775807L
#define __linux 1
#define __linux__ 1
#define __unix 1
#define __unix__ 1
#define __x86_64 1
#define __x86_64__ 1
#define __extension__
#define __PRETTY_FUNCTION__ __FUNCTION__
#define linux 1
#define unix 1
#define __dcc__ 1
