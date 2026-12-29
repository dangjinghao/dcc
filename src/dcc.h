#ifndef DCC_H
#define DCC_H
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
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
  int bit_offset;
  int bit_width;
};

typedef enum {
  RECORD_FORWARD,
  RECORD_DEFINING,
  RECORD_COMPLETE,
} RecordState;

struct Record {
  Member *members;
  bool is_packed;
  bool is_flexible;
  RecordState state;
  int size;
  int align;
  Record *origin; // original definition for private flexible-array layouts
};

struct EnumType {
  Token *tag;
  Type *integer_ty;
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

bool is_integer(Type *ty);
bool is_unsigned(Type *ty);
bool is_flonum(Type *ty);
bool is_numeric(Type *ty);
bool is_agg_type(Type *ty);
bool is_large_agg_type(Type *ty);
int type_size(Type *ty);
int type_align(Type *ty);
void type_set_align(Type *ty, int align);
bool is_same_type(Type *a, Type *b);
bool is_compatible(Type *t1, Type *t2);
bool is_compatible_unqualified(Type *t1, Type *t2);
Type *composite_type(Type *a, Type *b);
Type *unqualified_type(Type *ty);
bool is_atomic_type(Type *ty);
Type *unwrap_atomic(Type *ty);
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

typedef enum {
  ND_NULL_EXPR, // Do nothing
  ND_UNARY,     // Unary operator; see UnaryOp
  ND_BINARY,    // Binary operator; see BinaryOp
  ND_COND,      // ?:
  ND_MEMBER,    // . (struct member access)
  ND_LABEL_VAL, // [GNU] Labels-as-values
  ND_FUNCALL,   // Function call
  ND_STMT_EXPR, // [GNU] Statement expression
  ND_VAR,       // Variable
  ND_VLA_PTR,   //  VLA designator
  ND_NUM,       // Integer or fp
  ND_CAST,      // Type cast
  ND_MEMZERO,   // Zero-clear a stack variable
  ND_CAS,       // Atomic compare-and-swap
  ND_EXCH,      // Atomic exchange
  ND_ALLOCA,    // alloca
  ND_VA_START,  // va_start
  ND_VA_END,    // va_end
  ND_VA_COPY,   // va_copy
  // internal sequenced expression, returns the last expr,
  // used to replace comma lowering
  ND__SEQ,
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

// Expression node type
struct Expr {
  ExprKind kind : 16;         // Expression kind
  ValueCategory category : 8; // Value category before decay
  // Active member selected by kind: cast_kind for ND_CAST, unary_op for
  // ND_UNARY, binary_op for ND_BINARY.
  union {
    CastKind cast_kind : 8;
    BinaryOp binary_op : 8;
    UnaryOp unary_op : 8;
  };
  Type *ty; // Type, e.g. int or pointer to int or function calling return type
  Token *tok; // Representative token

  Expr *lhs; // Left-hand side
  Expr *rhs; // Right-hand side

  // ND_COND
  Expr *cond;
  Expr *then;
  Expr *_else;

  // ND_STMT_EXPR
  Stmt *body;

  // Struct member access
  Member *member;

  // Function call
  Type *func_ty;
  // ND_FUNCALL arguments or ND__SEQ expressions.
  union {
    ExprArray args;
    ExprSeq *_seq;
  };

  // Labels-as-values
  char *label;
  char *unique_label;
  // now it's used in LLVM backend
  // to support static variable in function refers labels-as-values
  Obj *parent_fn;

  // Atomic compare-and-swap
  Expr *cas_addr;
  Expr *cas_old;
  Expr *cas_new;

  // Variable
  Obj *var;

  // Numeric literal
  uint64_t val;
  long double fval;

  Type *compute_ty; // Compound assignment operation type before writeback
};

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
};

struct AsmStmt {
  Stmt base;
  char *asm_str;
};

struct GotoStmt {
  Stmt base;
  char *label;
  char *unique_label;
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
  long begin;
  long end;
};

struct SwitchStmt {
  Stmt base;
  Expr *cond;
  Stmt *then;
  char *break_label;
  CaseStmt *case_next;
  CaseStmt *default_case;
};

struct LabelStmt {
  Stmt base;
  char *label;
  char *unique_label;
  Stmt *stmt;
  LabelStmt *goto_next; // Label definition chain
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

struct Function {
  Stmt *body;
  ObjArray locals;
  int param_count;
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
  // Preserve legacy internal codegen for bare inline functions.
  uint32_t is_inline_internal : 1;

  uint32_t __unused__ : 26;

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
} EvalReason;

typedef struct {
  Expr *node;
  EvalReason reason;
} EvalFailure;

EvalStatus eval_ice(Expr *node, int64_t *out, EvalFailure *failure);
EvalStatus eval_array_len(Expr *node, int64_t *out, EvalFailure *failure);
noreturn void eval_error_reason(Expr *node, EvalReason reason);
bool is_null_pointer_constant(Expr *node);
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
