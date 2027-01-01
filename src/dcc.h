#ifndef DCC_H
#define DCC_H
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdnoreturn.h>
//
/// MISC
//

typedef struct Type Type;
typedef struct Token Token;
typedef struct Literal Literal;
typedef struct Expr Expr;
typedef struct Stmt Stmt;
typedef struct Obj Obj;
typedef struct Member Member;
typedef struct Record Record;
typedef struct EnumType EnumType;
typedef struct Initializer Initializer;
typedef struct Function Function;
typedef struct TranslationUnit TranslationUnit;

// Round up `n` to the nearest multiple of `align`. For instance,
// align_to(5, 8) returns 8 and align_to(11, 8) returns 16.
static inline int align_to(int n, int align) {
  return (n + align - 1) / align * align;
}

#define MAX(x, y) ((x) < (y) ? (y) : (x))
#define MIN(x, y) ((x) < (y) ? (x) : (y))
#define next_iter_count(p)                                                     \
  ({                                                                           \
    size_t number = 0;                                                         \
    for (typeof(p) n = p; n; n = n->next)                                      \
      number++;                                                                \
    number;                                                                    \
  })

//
/// tokenizer.c
//

typedef enum {
  TK_EOF,   // End-of-file markers
  TK_IDENT, // Identifiers
  TK_STR,   // String literals
  TK_NUM,   // Numeric literals

#define KEYWORD(kw, str) kw,
#define PUNCTUATOR(punct, str) punct,
#include "tokens.def"
#undef KEYWORD
#undef PUNCTUATOR

  TK_COUNT,
} TokenKind;

// Only TK_NUM and TK_STR tokens own a Literal. Allocating it separately keeps
// its address stable when the Token array grows or is compacted.
struct Literal {
  Type *ty; // TK_NUM or TK_STR
  union {
    char *str;
    uint64_t val;     // TK_NUM
    long double fval; // TK_NUM
  };
};

struct Token {
  TokenKind kind;
  int len;
  char *loc; // token location
  Literal *literal;
};

noreturn void error(char *fmt, ...);
noreturn void error_tok(Token *tok, char *fmt, ...);
noreturn void error_at(char *loc, char *fmt, ...);
void warn_tok(Token *tok, char *fmt, ...);

#include "array.h"

ARRAY_DEFINE(TokenArray, Token, token_array_push, 256)

// Look up the cpp-mapped filename and line for a source location.
bool get_source_loc(char *loc, char **filename, int *filename_len,
                    int *line_no);

// Tokenize the file. The returned array ends with a single TK_EOF token, which
// is included in len. Do not append after it is returned so token addresses
// stay stable. Returns a zero-initialized array if the file cannot be read.
TokenArray tokenize_file(char *path);

#ifdef unreachable
#undef unreachable
#endif
#define unreachable() error("internal error at %s:%d", __FILE__, __LINE__)
#define todo_impl(feat)                                                        \
  error("feature [%s] is waiting for being implemented at %s:%d", feat,        \
        __FILE__, __LINE__)
//
/// type.c
//

typedef enum {
  TY_VOID,
  TY_BOOL,
  TY_CHAR,
  TY_SCHAR,
  TY_UCHAR,
  TY_SHORT,
  TY_USHORT,
  TY_INT,
  TY_UINT,
  TY_LONG,
  TY_ULONG,
  TY_LLONG,
  TY_ULLONG,
  TY_FLOAT,
  TY_DOUBLE,
  TY_LDOUBLE,
  TY_ENUM,
  TY_PTR,
  TY_FUNC,
  TY_ARRAY,
  TY_VLA, // variable-length array
  TY_STRUCT,
  TY_UNION,
  TY_ATOMIC,
} TypeKind;

enum {
  QUAL_CONST = 1 << 0,
  QUAL_VOLATILE = 1 << 1,
  QUAL_RESTRICT = 1 << 2,
};

typedef enum {
  FUNC_NO_PROTO,
  FUNC_FIXED,
  FUNC_VARIADIC,
} FuncKind;

struct Type {
  TypeKind kind : 16;
  unsigned quals : 16;
  // Explicit alignment override, checked before Record->align so typedef
  // copies of struct/union types can carry an independent override;
  // 0 means natural alignment.
  int align_override;

  // Only the member selected by `kind` is live.
  union {
    struct {
      Type *base;
    } ptr;
    struct {
      Type *elem;
      int len;
    } array;
    struct {
      Type *elem;
      Expr *len;
      Obj *size;
    } vla;
    struct {
      Type *ret;
      Type **params;
      int count;
      FuncKind kind;
    } func;
    struct {
      Type *value;
    } atomic;
    Record *record;
    EnumType *enumeration;
  };
};

struct Member {
  Member *next;
  Type *ty;
  Token *tok; // for error message
  Token *name;
  int idx;
  int align;
  int offset;

  // Bitfield
  bool is_bitfield;
  bool has_explicit_align;
  int bit_offset;
  int bit_width;
};

typedef enum {
  TAG_FORWARD = 0, // Zero-initialized tags start as forward declarations.
  TAG_DEFINING,
  TAG_COMPLETE,
} TagState;

struct Record {
  Member *members;
  bool is_packed;
  bool is_flexible;
  TagState state;
  int size;
  int align;
  Record *origin; // original definition for private flexible-array layouts
};

struct EnumType {
  Token *tag;
  Type *integer_ty;
  TagState state;
};

extern Type *ty_void;
extern Type *ty_bool;

extern Type *ty_char;
extern Type *ty_schar;
extern Type *ty_uchar;

extern Type *ty_short;
extern Type *ty_ushort;
extern Type *ty_int;
extern Type *ty_uint;
extern Type *ty_long;
extern Type *ty_ulong;
extern Type *ty_llong;
extern Type *ty_ullong;

extern Type *ty_float;
extern Type *ty_double;
extern Type *ty_ldouble;

bool is_incomplete_enum_type(Type *ty);
bool is_integer(Type *ty);
bool is_unsigned(Type *ty);
bool is_flonum(Type *ty);
bool is_numeric(Type *ty);
bool is_agg_type(Type *ty);
bool is_large_agg_type(Type *ty);
typedef enum {
  ABI_NO_CLASS,
  ABI_INTEGER,
  ABI_SSE,
  ABI_SSEUP,
  ABI_X87,
  ABI_X87UP,
  ABI_COMPLEX_X87,
  ABI_MEMORY,
} ABIClass;

typedef struct {
  ABIClass lo;
  ABIClass hi;
} ABIClassification;

typedef struct {
  int gp;
  int sse;
} ABIRegCounts;

ABIClassification classify_sysv(Type *ty);
ABIRegCounts abi_register_counts(ABIClassification cls);
int type_size(Type *ty);
int type_align(Type *ty);
void type_set_align(Type *ty, int align);
bool is_same_type(Type *a, Type *b);
bool is_compatible(Type *t1, Type *t2);
bool is_compatible_unqualified(Type *t1, Type *t2);
Type *composite_type(Type *a, Type *b);
Type *unqualified_type(Type *ty);
// Query the non-atomic underlying kind and current-level qualifiers without
// copying the type.
TypeKind type_kind(Type *ty);
int type_quals(Type *ty);
bool is_atomic_type(Type *ty);
Type *type_base(Type *ty);
bool is_pointer_type(Type *ty);
Type *copy_type(Type *ty);
Type *qualify_type(Type *ty, int quals);
Type *atomic_of(Type *base);
Type *pointer_to(Type *base);
Type *func_type(Type *return_ty, Type **params, int param_count,
                FuncKind func_kind);
Type *array_of(Type *base, int size);
Type *vla_of(Type *base, Expr *expr);
Type *enum_type(void);
Type *struct_type(void);
Type *struct_full_type(size_t nmem, Type **members);
Type *struct_full_type2(size_t nmem, Type **members, int *members_attr_align);
Type *type_decay(Type *ty);
Type *type_integer_promotion(Type *ty);
Type *type_usual_arithmetic_conversion(Type *t1, Type *t2);

//
/// parser.c
//

// Expression kinds with their concrete node types and helper suffixes. ND_NUM
// has two concrete types selected by type; ND_BINARY compound assignments use
// CompoundAssignExpr with a BinaryExpr first member.
#define EXPR_KINDS(X)                                                          \
  X(ND_NULL_EXPR, NullExpr, null_expr)                                         \
  X(ND_UNARY, UnaryExpr, unary_expr)                                           \
  X(ND_BINARY, BinaryExpr, binary_expr)                                        \
  X(ND_COND, CondExpr, cond_expr)                                              \
  X(ND_MEMBER, MemberExpr, member_expr)                                        \
  X(ND_LABEL_VAL, LabelValExpr, label_val_expr)                                \
  X(ND_FUNCALL, FuncallExpr, funcall_expr)                                     \
  X(ND_STMT_EXPR, StmtExpr, stmt_expr)                                         \
  X(ND_VAR, VarExpr, var_expr)                                                 \
  X(ND_VLA_PTR, VlaPtrExpr, vla_ptr_expr)                                      \
  X(ND_NUM, IntegerExpr, integer_expr)                                         \
  X(ND_CAST, CastExpr, cast_expr)                                              \
  X(ND_MEMZERO, MemzeroExpr, memzero_expr)                                     \
  X(ND_CAS, CasExpr, cas_expr)                                                 \
  X(ND_EXCH, ExchExpr, exch_expr)                                              \
  X(ND_ATOMIC_FETCH, AtomicFetchExpr, atomic_fetch_expr)                       \
  X(ND_ATOMIC_LOAD, AtomicLoadExpr, atomic_load_expr)                          \
  X(ND_ATOMIC_STORE, AtomicStoreExpr, atomic_store_expr)                       \
  X(ND_ATOMIC_FENCE, AtomicFenceExpr, atomic_fence_expr)                       \
  X(ND_ALLOCA, AllocaExpr, alloca_expr)                                        \
  X(ND_VA_ARG, VaArgExpr, va_arg_expr)                                         \
  X(ND_VA_START, VaStartExpr, va_start_expr)                                   \
  X(ND_VA_END, VaEndExpr, va_end_expr)                                         \
  X(ND_VA_COPY, VaCopyExpr, va_copy_expr)                                      \
  X(ND_EXPECT, ExpectExpr, expect_expr)                                        \
  X(ND_BIT_COUNT, BitCountExpr, bit_count_expr)                                \
  X(ND_FRAME_ADDRESS, FrameAddressExpr, frame_address_expr)                    \
  X(ND__SEQ, SeqExpr, seq_expr)

typedef enum {
#define X(K, T, F) K,
  EXPR_KINDS(X)
#undef X
} ExprKind;

// Statement kinds with their concrete node types and helper suffixes.
#define STMT_KINDS(X)                                                          \
  X(ND_RETURN, ReturnStmt, return_stmt)                                        \
  X(ND_IF, IfStmt, if_stmt)                                                    \
  X(ND_FOR, ForStmt, for_stmt)                                                 \
  X(ND_DO, DoStmt, do_stmt)                                                    \
  X(ND_SWITCH, SwitchStmt, switch_stmt)                                        \
  X(ND_CASE, CaseStmt, case_stmt)                                              \
  X(ND_BLOCK, BlockStmt, block_stmt)                                           \
  X(ND_GOTO, GotoStmt, goto_stmt)                                              \
  X(ND_GOTO_EXPR, GotoExprStmt, goto_expr_stmt)                                \
  X(ND_LABEL, LabelStmt, label_stmt)                                           \
  X(ND_EXPR_STMT, ExprStmt, expr_stmt)                                         \
  X(ND_ASM, AsmStmt, asm_stmt)

typedef enum {
#define X(K, T, F) K,
  STMT_KINDS(X)
#undef X
} StmtKind;

typedef enum {
  BO_ADD,           // +
  BO_SUB,           // -
  BO_MUL,           // *
  BO_DIV,           // /
  BO_MOD,           // %
  BO_BITAND,        // &
  BO_BITOR,         // |
  BO_BITXOR,        // ^
  BO_SHL,           // <<
  BO_SHR,           // >>
  BO_EQ,            // ==
  BO_NE,            // !=
  BO_LT,            // <
  BO_LE,            // <=
  BO_LOGAND,        // &&
  BO_LOGOR,         // ||
  BO_ASSIGN,        // =
  BO_COMMA,         // ,
  BO_ADD_ASSIGN,    // +=
  BO_SUB_ASSIGN,    // -=
  BO_MUL_ASSIGN,    // *=
  BO_DIV_ASSIGN,    // /=
  BO_MOD_ASSIGN,    // %=
  BO_BITAND_ASSIGN, // &=
  BO_BITOR_ASSIGN,  // |=
  BO_BITXOR_ASSIGN, // ^=
  BO_SHL_ASSIGN,    // <<=
  BO_SHR_ASSIGN,    // >>=
} BinaryOp;

static inline bool is_compound_assign_op(BinaryOp op) {
  switch (op) {
  case BO_ADD_ASSIGN:
  case BO_SUB_ASSIGN:
  case BO_MUL_ASSIGN:
  case BO_DIV_ASSIGN:
  case BO_MOD_ASSIGN:
  case BO_BITAND_ASSIGN:
  case BO_BITOR_ASSIGN:
  case BO_BITXOR_ASSIGN:
  case BO_SHL_ASSIGN:
  case BO_SHR_ASSIGN:
    return true;
  default:
    return false;
  }
}

typedef enum {
  UO_NEG,      // unary -
  UO_BITNOT,   // ~
  UO_NOT,      // !
  UO_ADDR,     // unary &
  UO_DEREF,    // unary *
  UO_POST_INC, // i++
  UO_POST_DEC, // i--
} UnaryOp;

// Ordered sequence of expression nodes for ND__SEQ.
ARRAY_DEFINE(ExprSeq, Expr *, seq_push, 8)
// Ordered argument list for ND_FUNCALL.
ARRAY_DEFINE(ExprArray, Expr *, expr_array_push, 4)

typedef enum {
  VC_NONE = 0,
  VC_RVALUE,
  VC_LVALUE,
  VC_FUNCTION,
} ValueCategory;

typedef enum {
  CAST_NONE = 0,
  CAST_EXPLICIT,
  CAST_LVALUE_TO_RVALUE,
  CAST_ARRAY_TO_POINTER,
  CAST_FUNCTION_TO_POINTER,
  CAST_INTEGRAL,
  CAST_FLOATING,
  CAST_POINTER,
  CAST_NOOP,
  CAST_TO_VOID,
} CastKind;

// Expression node common header. Concrete expression structs start with Expr.
struct Expr {
  ExprKind kind : 16;         // Expression kind
  ValueCategory category : 8; // Value category before decay
  // Active member selected by kind: cast_kind for ND_CAST, unary_op for
  // ND_UNARY, binary_op for ND_BINARY and ND_ATOMIC_FETCH.
  union {
    CastKind cast_kind : 8;
    BinaryOp binary_op : 8;
    UnaryOp unary_op : 8;
  };
  Type *ty; // Type, e.g. int or pointer to int or function calling return type
  Token *tok; // Representative token
};

#define X(K, T, F) typedef struct T T;
EXPR_KINDS(X)
#undef X
typedef struct FloatExpr FloatExpr;
typedef struct CompoundAssignExpr CompoundAssignExpr;

// Concrete expression structs keep only the fields required by their kind.
struct NullExpr {
  Expr base;
};

struct UnaryExpr {
  Expr base;
  Expr *lhs;
};

struct BinaryExpr {
  Expr base;
  Expr *lhs;
  Expr *rhs;
};

// Compound assignment uses the ordinary binary layout plus its operation type.
struct CompoundAssignExpr {
  BinaryExpr base;
  Type *compute_ty; // Operation type before writeback
};

struct CondExpr {
  Expr base;
  Expr *cond;
  Expr *then; // NULL for GNU `cond ?: else` (omitted middle operand)
  Expr *_else;
};

struct MemberExpr {
  Expr base;
  Expr *lhs;
  Member *member;
};

struct LabelValExpr {
  Expr base;
  char *label;
  char *unique_label;
  // Used in LLVM backend for static variables in a function that refer to
  // labels-as-values.
  Obj *parent_fn;
};

struct FuncallExpr {
  Expr base;
  Expr *lhs;
  Type *func_ty;
  ExprArray args;
};

// Per-VLA saved stack pointer, linked into the active VLA chain.
typedef struct VlaScope VlaScope;
struct VlaScope {
  VlaScope *parent;
  intptr_t save;
};

struct StmtExpr {
  Expr base;
  Stmt *body;
  VlaScope *vla_restore;
};

struct VarExpr {
  Expr base;
  Obj *var;
};

struct VlaPtrExpr {
  Expr base;
  Obj *var;
};

struct IntegerExpr {
  Expr base;
  uint64_t val;
};

struct FloatExpr {
  Expr base;
  long double fval;
};

struct CastExpr {
  Expr base;
  Expr *lhs;
};

struct MemzeroExpr {
  Expr base;
  Obj *var;
};

typedef struct {
  Expr *expr; // memory-order expression, NULL for implicit seq_cst
  int value;  // folded memory_order 0..5, or -1 if evaluated at runtime
} AtomicOrder;

struct CasExpr {
  Expr base;
  Expr *cas_addr;
  Expr *cas_old;
  Expr *cas_new;
  AtomicOrder order;      // success memory order
  AtomicOrder fail_order; // failure memory order
  bool is_weak;
};

struct ExchExpr {
  Expr base;
  Expr *lhs;
  Expr *rhs;
  AtomicOrder order;
};

struct AtomicFetchExpr {
  Expr base;
  Expr *lhs; // pointer to the atomic object
  Expr *rhs; // value operand
  AtomicOrder order;
};

struct AtomicLoadExpr {
  Expr base;
  Expr *lhs; // pointer to the atomic object
  AtomicOrder order;
};

struct AtomicStoreExpr {
  Expr base;
  Expr *lhs; // pointer to the atomic object
  Expr *rhs; // value operand
  AtomicOrder order;
};

struct AtomicFenceExpr {
  Expr base;
  bool is_signal;
  AtomicOrder order;
};

struct AllocaExpr {
  Expr base;
  Expr *lhs;
  VlaScope *vla; // Owning VLA, NULL for __builtin_alloca.
};

struct VaArgExpr {
  Expr base;
  Expr *lhs; // va_list pointer after decay
};

struct VaStartExpr {
  Expr base;
  Expr *lhs;
  Expr *rhs; // Kept for the frontend tree; unused by the LLVM backend.
};

struct VaEndExpr {
  Expr base;
  Expr *lhs;
};

struct VaCopyExpr {
  Expr base;
  Expr *lhs;
  Expr *rhs;
};

struct FrameAddressExpr {
  Expr base;
};

struct ExpectExpr {
  Expr base;
  Expr *value;
  Expr *expected;
};

struct BitCountExpr {
  Expr base;
  Expr *arg; // already converted to the builtin's unsigned argument type
  bool trailing;
};

struct SeqExpr {
  Expr base;
  ExprSeq *_seq;
};

// Allocate each concrete expression type with its common header initialized.
#define X(K, T, F)                                                             \
  static inline T *new_##F(Token *tok) {                                       \
    T *node = calloc(1, sizeof(T));                                            \
    if (!node)                                                                 \
      error("out of memory");                                                  \
    node->base.kind = K;                                                       \
    node->base.tok = tok;                                                      \
    return node;                                                               \
  }
EXPR_KINDS(X)
#undef X

// ND_NUM and compound assignment select a distinct concrete allocation.
static inline FloatExpr *new_float_expr(Token *tok) {
  FloatExpr *node = calloc(1, sizeof(FloatExpr));
  if (!node)
    error("out of memory");
  node->base.kind = ND_NUM;
  node->base.tok = tok;
  return node;
}

static inline CompoundAssignExpr *new_compound_assign_expr(Token *tok) {
  CompoundAssignExpr *node = calloc(1, sizeof(CompoundAssignExpr));
  if (!node)
    error("out of memory");
  node->base.base.kind = ND_BINARY;
  node->base.base.tok = tok;
  return node;
}

// Checked downcasts for generic Expr pointers. as_binary_expr also accepts
// compound assignments because CompoundAssignExpr starts with BinaryExpr.
#define X(K, T, F)                                                             \
  static inline T *as_##F(Expr *node) {                                        \
    assert(node && node->kind == K &&                                          \
           (K != ND_NUM || !node->ty || !is_flonum(node->ty)));                \
    return (T *)node;                                                          \
  }
EXPR_KINDS(X)
#undef X

static inline FloatExpr *as_float_expr(Expr *node) {
  assert(node && node->kind == ND_NUM && node->ty && is_flonum(node->ty));
  return (FloatExpr *)node;
}

static inline CompoundAssignExpr *as_compound_assign_expr(Expr *node) {
  assert(node && node->kind == ND_BINARY &&
         is_compound_assign_op(node->binary_op));
  return (CompoundAssignExpr *)node;
}

// Statement node common header. Concrete statement structs start with Stmt.
struct Stmt {
  StmtKind kind : 16; // Statement kind
  Token *tok;         // Representative token
  Stmt *next;         // Next statement in a list
};

#define X(K, T, F) typedef struct T T;
STMT_KINDS(X)
#undef X

struct ExprStmt {
  Stmt base;
  Expr *expr;
};

struct ReturnStmt {
  Stmt base;
  Expr *expr;
};

struct GotoExprStmt {
  Stmt base;
  Expr *expr;
};

struct BlockStmt {
  Stmt base;
  Stmt *body;
  VlaScope *vla_restore;
};

struct AsmStmt {
  Stmt base;
  char *asm_str;
};

struct GotoStmt {
  Stmt base;
  char *label;
  char *unique_label;
  VlaScope *vla_chain;   // Active VLA chain at this jump.
  VlaScope *vla_restore; // Oldest VLA exited by this jump.
};

struct IfStmt {
  Stmt base;
  Expr *cond;
  Stmt *then;
  Stmt *_else;
};

struct ForStmt {
  Stmt base;
  Expr *cond;
  Stmt *then;
  Stmt *init;
  Expr *inc;
  char *break_label;
  char *cont_label;
  VlaScope *vla_restore; // Oldest VLA declared in the for-init scope.
};

struct DoStmt {
  Stmt base;
  Expr *cond;
  Stmt *then;
  char *break_label;
  char *cont_label;
};

struct CaseStmt {
  Stmt base;
  char *label;
  Stmt *stmt;
  CaseStmt *case_next;
  uint64_t begin;
  uint64_t end;
};

struct SwitchStmt {
  Stmt base;
  Expr *cond;
  Stmt *then;
  char *break_label;
  CaseStmt *case_next;
  CaseStmt *default_case;
  VlaScope *vla_chain; // VLA chain at switch dispatch.
};

struct LabelStmt {
  Stmt base;
  char *label;
  char *unique_label;
  Stmt *stmt;
  LabelStmt *goto_next; // Label definition chain
  VlaScope *vla_chain;  // Active VLA chain at the label.
};

// Checked downcasts for generic Stmt pointers.
#define X(K, T, F)                                                             \
  static inline T *as_##F(Stmt *stmt) {                                        \
    assert(stmt && stmt->kind == K);                                           \
    return (T *)stmt;                                                          \
  }
STMT_KINDS(X)
#undef X

ARRAY_DEFINE(ObjArray, Obj *, obj_array_push, 16)

typedef enum {
  OBJ_LOCAL,
  OBJ_GLOBAL,
  OBJ_FUNCTION,
} ObjKind;

typedef enum {
  LINK_NONE = 0,
  LINK_INTERNAL,
  LINK_EXTERNAL,
} Linkage;

typedef enum {
  VISIBILITY_UNSPECIFIED = 0,
  VISIBILITY_DEFAULT,
  VISIBILITY_HIDDEN,
} Visibility;

// GNU always_inline/noinline policy, independent of C11 inline/linkage.
typedef enum {
  INLINE_DEFAULT = 0,
  INLINE_ALWAYS,
  INLINE_NEVER,
} InlinePolicy;

struct Function {
  Stmt *body;
  ObjArray locals;
  int param_count;
  // Explicit alloca has an independent lifetime and computed goto can enter
  // VLA scopes; conservatively disable all VLA restores in such functions.
  bool disable_vla_restore;
  bool has_label_address;
};

struct Obj {
  Obj *next;
  char *name; // Variable name
  Type *ty;   // Type
  Token *tok; // representative token
  // Could be used to store codegen data
  // e.g. offset for x86 asm backend
  // or LLVMValueRef(pointer) saved the reference to this obj for llvm backend
  intptr_t codegen_data;

  ObjKind kind;
  Linkage linkage;
  uint32_t is_definition : 1;
  uint32_t is_live : 1;
  // common linkage attribute
  uint32_t is_tentative : 1;
  uint32_t is_tls : 1; // thread local
  uint32_t is_inline : 1;
  // A file-scope declaration requires the body to provide an external
  // definition.
  uint32_t requires_external_definition : 1;
  // Function declared with the C11 _Noreturn specifier.
  uint32_t is_noreturn : 1;
  // Backing object for a compound literal.
  uint32_t is_compound_literal : 1;
  // Explicit GNU visibility attribute; distinct from the default setting.
  Visibility visibility : 2;
  // GNU always_inline/noinline policy; independent of C11 is_inline.
  InlinePolicy inline_policy : 2;

  uint32_t __unused__ : 20;

  int align; // alignment

  // Active member is init for globals and fn for functions.
  // A function prototype has fn == NULL; only a definition owns a Function.
  union {
    Initializer *init;
    Function *fn;
  };
  // asm-label, e.g.
  // extern int fscanf (FILE *__restrict __stream, const char *__restrict
  // __format, ...) __asm__ ("" "__isoc99_fscanf");
  char *asm_label;
};

// C11 6.7.4: only the complete set of file-scope declarations settles this.
static inline bool is_inline_definition(Obj *fn) {
  return fn->kind == OBJ_FUNCTION && fn->is_definition &&
         fn->linkage == LINK_EXTERNAL && !fn->requires_external_definition;
}

// Pure C11 inline definitions are skipped unless GNU always_inline needs a
// body available for the always-inline pass.
static inline bool should_skip_inline_definition(Obj *fn) {
  // Always_inline bodies with label addresses must not leave blockaddress.
  return is_inline_definition(fn) && (fn->inline_policy != INLINE_ALWAYS ||
                                      (fn->fn && fn->fn->has_label_address));
}

typedef enum {
  CONST_INT,
  CONST_FLOAT,
  CONST_ADDR,
} ConstValueKind;

typedef struct ConstValue {
  ConstValueKind kind;
  Type *ty;
  union {
    uint64_t integer;
    long double floating;
    struct {
      Expr *base;
      int64_t offset;
    } addr;
  };
} ConstValue;

// This struct represents a variable initializer. Since initializers
// can be nested (e.g. `int x[2][2] = {{1, 2}, {3, 4}}`), this struct
// is a tree data structure.
struct Initializer {
  Type *ty;
  Token *tok;
  bool is_flexible;

  // If it's not an aggregate type and has an initializer,
  // `expr` has an initialization expression.
  Expr *expr;
  // Cached value for explicit static-initializer leaves; implicit zeros
  // leave this NULL.
  ConstValue *value;

  // If it's an initializer for an aggregate type (e.g. array or struct),
  // `children` has initializers for its children.
  Initializer **children;

  // Only one member can be initialized for a union.
  // `mem` is used to clarify which member is initialized.
  Member *mem;
};

//
/// sema.c
//

Expr *new_cast(Expr *expr, Type *ty);
Expr *new_explicit_cast(Expr *expr, Type *ty);
void sema_expr(Expr *node);
void sema_stmt(Stmt *node);
void sema_init_assign(Expr *node);
void sema_comma_preserve(Expr *node);
Expr *sema_value(Expr *node);
Expr *integer_promotion(Expr *node);
Expr *sema_unary_plus(Expr *node);
Expr *sema_assign_convert(Type *dst, Expr *expr);
Expr *sema_atomic_is_lock_free(Expr *arg, Token *tok);

//
/// parser.c
//

void parse(TranslationUnit *tu);

//
/// consteval.c
//

typedef enum {
  EVAL_OK,
  EVAL_NOT_CONSTANT,
  EVAL_INVALID,
} EvalStatus;

typedef enum {
  EVAL_REASON_NONE,
  EVAL_REASON_INT_OVERFLOW,
  EVAL_REASON_DIV_ZERO,
  EVAL_REASON_MOD_ZERO,
  EVAL_REASON_SHIFT_COUNT,
  EVAL_REASON_LEFT_SHIFT,
  EVAL_REASON_BIT_COUNT_ZERO,
} EvalReason;

typedef struct {
  Expr *node;
  EvalReason reason;
} EvalFailure;

uint64_t convert_int_constant(Type *ty, uint64_t val);
EvalStatus eval_ice(Expr *node, int64_t *out, EvalFailure *failure);
EvalStatus eval_array_len(Expr *node, int64_t *out, EvalFailure *failure);
noreturn void eval_error_reason(Expr *node, EvalReason reason);
bool is_null_pointer_constant(Expr *node);
bool try_fold_integer(Expr *node, int64_t *out);
void sema_static_initializer(Initializer *init);

//
// codegen
//

void codegen(TranslationUnit *tu, FILE *out, bool gen_asm);

//
/// strings.c
//

char *format(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
char *visual_bytes(const char *s, const size_t len);
bool str_startswithcase(const char *str, const char *substr);
bool str_startswith(const char *str, const char *substr);
bool str_endswith(const char *p, const char *q);
bool str_endswithcase(const char *p, const char *q);

ARRAY_DEFINE(StringArray, char *, strarray_push, 8)

//
/// hashmap.c
//

typedef struct {
  char *key;
  int keylen;
  void *val;
} HashEntry;

typedef struct {
  HashEntry *buckets;
  int capacity;
  int used;
} HashMap;

struct TranslationUnit {
  TokenArray tokens;
  Obj *globals;
  HashMap symbols;
};

void *hashmap_get(HashMap *map, char *key);
void *hashmap_get2(HashMap *map, char *key, int keylen);
void hashmap_put(HashMap *map, char *key, void *val);
void hashmap_put2(HashMap *map, char *key, int keylen, void *val);
void hashmap_delete(HashMap *map, char *key);
void hashmap_delete2(HashMap *map, char *key, int keylen);
void hashmap_destroy(HashMap *map);
void hashmap_clear(HashMap *map);
bool hashmap_entry_valid(HashEntry *e);

#define hashmap_foreach(map, entry)                                            \
  for (int __hashmap_i = 0; __hashmap_i < (map)->capacity; __hashmap_i++)      \
    if (hashmap_entry_valid((map)->buckets + __hashmap_i))                     \
      for (HashEntry *entry = (map)->buckets + __hashmap_i, *__once = NULL;    \
           !__once; __once = (void *)1)

//
/// unicode.c
//

bool is_ident2(uint32_t c);
bool is_ident1(uint32_t c);
int utf8_encode(char *buf, uint32_t code_point);
uint32_t utf8_decode(char **new_pos, char *p);
int utf8_display_width(char *p, int len);

//
/// args.c
//

typedef enum {
  FILETYPE_NONE,
  FILETYPE_C,
  FILETYPE_ASM,
  FILETYPE_OBJ,
  FILETYPE_AR,
  FILETYPE_DSO,
} InputFileType;

typedef struct {
  char *path;
  InputFileType type;
} InputFile;

typedef struct {
  InputFile *data;
  int len;
} InputFileArray;

void parse_args(int argc, char **argv);
extern bool opt_cc1;
extern bool opt_skip_verify;
extern bool opt_S;
extern bool opt_c;
extern bool opt_E;
extern bool opt_hash_hash_hash;
extern bool opt_emit_llvm;
extern bool opt_static;
extern bool opt_shared;
extern bool opt_fcommon;
extern bool opt_fpic;

extern char *opt_cc1_output;
extern char *opt_cc1_filename;
extern char *opt_cc1_input;
extern char *opt_o;

extern InputFileArray opt_inputfiles;
extern StringArray opt_ld_extra_args;
extern StringArray opt_cpp_extra_args;

extern bool opt_M;
extern bool opt_MD;
extern bool opt_MM;
extern bool opt_MMD;
extern bool opt_MP;
extern bool opt_MG;
extern char *opt_MF;
extern char *opt_MT;

//
/// pathlib.c
//

char *path_new_tmpfile();
void path_fcp(FILE *dst, FILE *src);
char *path_get_exedir();
void path_cp(const char *dst, const char *src);
char *path_new_replaced_suffix(const char *path, const char *suffix);
char *path_find_file(const char *pattern);
bool path_exists(const char *path);

#endif
