#include "dcc.h"
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// Scope for local variables, global variables, typedefs
// or enum constants
typedef struct {
  Obj *var;
  Type *type_def;
  Type *enum_ty;
  int enum_val;
} VarScope;

// Represents a block scope.
typedef struct Scope Scope;
struct Scope {
  Scope *next;

  // C has two block scopes; one is for variables/typedefs and
  // the other is for struct/union/enum tags.
  HashMap vars;
  HashMap tags;
};

// Variable attributes such as typedef or extern.
typedef struct {
  bool is_typedef;
  bool is_static;
  bool is_extern;
  bool is_inline;
  bool is_tls;
  int align;
} VarAttr;

// Parameter declaration names belong to the declarator being parsed, not to
// the shared Type graph. Definition bodies use this array to bind local names
// by parameter index.
typedef struct ParamDecl ParamDecl;
struct ParamDecl {
  Token *name;
  Token *name_pos;
};

ARRAY_DEFINE(ParamDeclArray, ParamDecl, param_decl_array_push, 8)
ARRAY_DEFINE(TypeArray, Type *, type_array_push, 8)

// Declarator separates the declared name and parameter names from Type.
typedef struct {
  Type *ty;
  Token *name;
  Token *name_pos;
  ParamDeclArray params;
} Declarator;

// For local variable initializer.
typedef struct InitDesg InitDesg;
struct InitDesg {
  InitDesg *next;
  int idx;
  Member *member;
  Obj *var;
};

// Control-flow context for an enclosing loop or switch.
typedef struct ControlContext ControlContext;
struct ControlContext {
  ControlContext *prev;
  Node *node;
};

// Context for the function definition currently being parsed.
typedef struct {
  Obj *obj;
  Node *gotos;
  Node *labels;
  ControlContext *control;
} FunctionContext;

typedef struct Parser Parser;
struct Parser {
  TranslationUnit *tu;
  Token *tok;
  Scope *scope;
  int unique_id;
  FunctionContext *fn;
};

typedef enum {
  BP_NONE = 0,
  BP_COMMA,
  BP_ASSIGN,
  BP_CONDITIONAL,
  BP_LOGOR,
  BP_LOGAND,
  BP_BITOR,
  BP_BITXOR,
  BP_BITAND,
  BP_EQUALITY,
  BP_RELATIONAL,
  BP_SHIFT,
  BP_ADD,
  BP_MUL,
  BP_PREFIX,
  BP_POSTFIX,
} BindingPower;

static Token *peek(Parser *p) { return p->tok; }

// Look ahead without moving the cursor. Once EOF is reached, stay there.
static Token *lookahead(Parser *p, int n) {
  Token *tok = p->tok;
  for (int i = 0; i < n && tok->kind != TK_EOF; i++)
    tok++;
  return tok;
}

// Consume and return the current token without moving past EOF.
static Token *advance(Parser *p) {
  Token *tok = p->tok;
  if (tok->kind != TK_EOF)
    p->tok = tok + 1;
  return tok;
}

static bool check(Parser *p, TokenKind tk) { return peek(p)->kind == tk; }

static bool consume(Parser *p, TokenKind tk) {
  if (!check(p, tk))
    return false;
  advance(p);
  return true;
}

static bool token_equal(Token *tok, char *str) {
  return strlen(str) == tok->len && memcmp(tok->loc, str, tok->len) == 0;
}

static bool check_text(Parser *p, char *str) {
  return token_equal(peek(p), str);
}

static bool consume_text(Parser *p, char *str) {
  if (!check_text(p, str))
    return false;
  advance(p);
  return true;
}

static char *token_kind_str(TokenKind tk) {
  switch (tk) {
#define XMACRO(kw, str)                                                        \
  case kw:                                                                     \
    return str;
#define PMACRO(punct, str)                                                     \
  case punct:                                                                  \
    return str;
#include "tokens.h"
#undef XMACRO
#undef PMACRO
  case TK_EOF:
    return "<EOF>";
  case TK_IDENT:
    return "<IDENT>";
  case TK_STR:
    return "<STR>";
  case TK_NUM:
    return "<NUM>";
  }
  return "?";
}

static Token *expect(Parser *p, TokenKind tk) {
  Token *tok = peek(p);
  if (tok->kind != tk)
    error_tok(tok, "expected '%s'", token_kind_str(tk));
  return advance(p);
}

static bool is_typename(Parser *p, Token *tok);
static Type *declspec(Parser *p, VarAttr *attr);
static Type *typename(Parser *p);
static Type *enum_specifier(Parser *p);
static Type *typeof_specifier(Parser *p);
static Declarator type_suffix(Parser *p, Declarator decl);
static Declarator declarator(Parser *p, Type *ty);
static Declarator declarator_inner(Parser *p, Declarator decl);
static Node *declaration(Parser *p, Type *basety, VarAttr *attr,
                         bool is_global);
static void array_initializer2(Parser *p, Initializer *init, int i);
static void struct_initializer2(Parser *p, Initializer *init, Member *mem);
static void initializer2(Parser *p, Initializer *init);
static Initializer *initializer(Parser *p, Type *ty, Type **new_ty);
static Node *lvar_initializer(Parser *p, Obj *var);
static void gvar_initializer(Parser *p, Obj *var);
static Node *compound_stmt(Parser *p);
static Node *stmt(Parser *p);
static Node *expr_stmt(Parser *p);
static Node *expr(Parser *p);
static int64_t eval_lval_addr_offset(Node *node, Node **label_node);
static uint64_t convert_int_constant(Type *ty, uint64_t val);
static bool convert_float_constant(long double val, Type *ty, uint64_t *out);
static bool is_const_expr(Node *node);
static int64_t const_expr(Parser *p);
static Node *assign(Parser *p);
static Node *parse_expr(Parser *p, int min_bp);
static Node *parse_tail(Parser *p, Node *lhs, int min_bp);
static Node *parse_infix(Parser *p, Node *lhs, Token *tok, int min_bp);
static Node *parse_prefix(Parser *p, bool allow_cast);
static Node *parse_postfix(Parser *p, Node *lhs, Token *tok);
static Node *parse_unary(Parser *p);
static Node *conditional(Parser *p);
static Member *get_struct_member(Type *ty, Token *tok);
static Type *struct_decl(Parser *p);
static Type *union_decl(Parser *p);
static Node *funcall(Parser *p, Node *node);
static Node *primary(Parser *p);
static void parse_typedef(Parser *p, Type *basety);
static void parse_gvar_decl(Parser *p, VarAttr *attr, Declarator *decl,
                            bool is_global);
static bool parse_func_decl(Parser *p, VarAttr *attr, Declarator *decl);
static void attribute_list(Parser *p, Type *ty, bool record_definition);
static void parse_asm_label(Parser *p, Obj *fn);

static int align_down(int n, int align) {
  return align_to(n - align + 1, align);
}

static void enter_scope(Parser *p) {
  Scope *sc = calloc(1, sizeof(Scope));
  sc->next = p->scope;
  p->scope = sc;
}

static void leave_scope(Parser *p) { p->scope = p->scope->next; }

// Find a variable in the scope chain.
static VarScope *lookup_var(Parser *p, Token *tok) {
  for (Scope *sc = p->scope; sc; sc = sc->next) {
    VarScope *sc2 = hashmap_get2(&sc->vars, tok->loc, tok->len);
    if (sc2)
      return sc2;
  }
  return NULL;
}

// Find a linkage symbol by name.
static Obj *lookup_symbol(Parser *p, Token *tok) {
  return hashmap_get2(&p->tu->symbols, tok->loc, tok->len);
}

static void put_symbol(Parser *p, Obj *var) {
  hashmap_put(&p->tu->symbols, var->name, var);
}

static Type *find_tag(Parser *p, Token *tok) {
  for (Scope *sc = p->scope; sc; sc = sc->next) {
    Type *ty = hashmap_get2(&sc->tags, tok->loc, tok->len);
    if (ty)
      return ty;
  }
  return NULL;
}

static Type *lookup_current_tag(Parser *p, Token *tok) {
  return hashmap_get2(&p->scope->tags, tok->loc, tok->len);
}

static Node *new_node(NodeKind kind, Token *tok) {
  Node *node = calloc(1, sizeof(Node));
  node->kind = kind;
  node->tok = tok;
  return node;
}

static Node *new_binary(NodeKind kind, Node *lhs, Node *rhs, Token *tok) {
  Node *node = new_node(kind, tok);
  node->lhs = lhs;
  node->rhs = rhs;
  sema_expr(node);
  return node;
}

static Node *new_unary(NodeKind kind, Node *expr, Token *tok) {
  Node *node = new_node(kind, tok);
  node->lhs = expr;
  sema_expr(node);
  return node;
}

static Node *new_member_node(Node *lhs, Member *mem, Token *tok) {
  Node *node = new_node(ND_MEMBER, tok);
  node->lhs = lhs;
  node->member = mem;
  sema_expr(node);
  return node;
}

static Node *new_expr_stmt(Node *expr, Token *tok) {
  Node *node = new_node(ND_EXPR_STMT, tok);
  node->lhs = expr;
  sema_stmt(node);
  return node;
}

static Node *new_seq(Token *tok) {
  Node *node = new_node(ND__SEQ, tok);
  node->_seq = calloc(1, sizeof(NodeSeq));
  if (!node->_seq)
    error("out of memory");
  return node;
}

static void seq_add_node(Node *seq_node, Node *new_node) {
  seq_push(seq_node->_seq, new_node);
}

// used to represent some basic int type constant value
static Node *new_num(int val, Token *tok) {
  Node *node = new_node(ND_NUM, tok);
  node->val = (uint64_t)val;
  node->ty = ty_int;
  sema_expr(node);
  return node;
}

// used to represent some ulong type constant value
static Node *new_ulong(unsigned long val, Token *tok) {
  Node *node = new_node(ND_NUM, tok);
  node->val = val;
  node->ty = ty_ulong;
  sema_expr(node);
  return node;
}

static Node *new_var_node(Obj *var, Token *tok) {
  Node *node = new_node(ND_VAR, tok);
  node->var = var;
  sema_expr(node);
  return node;
}

static Node *new_vla_ptr(Obj *var, Token *tok) {
  Node *node = new_node(ND_VLA_PTR, tok);
  node->var = var;
  sema_expr(node);
  return node;
}

static VarScope *push_scope(Parser *p, char *name) {
  VarScope *sc = calloc(1, sizeof(VarScope));
  hashmap_put(&p->scope->vars, name, sc);
  return sc;
}

static VarScope *lookup_current_scope(Parser *p, char *name) {
  return hashmap_get(&p->scope->vars, name);
}

// Bind a name in the current scope without overwriting conflicts.
static void bind_var(Parser *p, Token *tok, char *name, Obj *var) {
  VarScope *sc = lookup_current_scope(p, name);
  if (sc) {
    if (sc->var != var)
      error_tok(tok, "redeclared as a different kind of symbol");
    return;
  }
  push_scope(p, name)->var = var;
}

// Resolve C linkage for a file-scope variable or function declaration,
// including block-scope extern declarations that refer to file-scope linkage.
static Linkage linkage_for_decl(Parser *p, Token *name, VarAttr *attr,
                                Obj *prev, bool is_function) {
  if (attr->is_static && attr->is_extern)
    error_tok(name, "static and extern may not be used together");

  Linkage linkage;
  if (attr->is_static) {
    linkage = LINK_INTERNAL;
  } else if (is_function || attr->is_extern) {
    // Inherit only from a currently visible linkage declaration.
    VarScope *sc = lookup_var(p, name);
    if (sc && sc->var && sc->var->linkage != LINK_NONE)
      linkage = sc->var->linkage;
    else
      linkage = LINK_EXTERNAL;
  } else {
    linkage = LINK_EXTERNAL;
  }

  if (prev && prev->linkage != LINK_NONE && prev->linkage != linkage) {
    if (is_function && attr->is_static)
      error_tok(name, "static declaration of non-static function");
    if (is_function)
      error_tok(name, "conflicting linkage for function");
    error_tok(name, "static declaration conflicts with a same name non-static "
                    "declaration");
  }
  return linkage;
}

// f() without a prototype has no prototype parameter list.
static bool is_no_proto_func(Type *ty) {
  return ty->kind == TY_FUNC && ty->func.kind == FUNC_NO_PROTO;
}

// An empty-list function definition conflicts with a prototype that has
// parameters; only the parser knows which declaration is a definition.
static bool no_proto_def_conflicts(Type *old_ty, bool old_def, Type *new_ty,
                                   bool new_def) {
  return (is_no_proto_func(old_ty) && old_def && new_ty->func.count > 0) ||
         (is_no_proto_func(new_ty) && new_def && old_ty->func.count > 0);
}

static bool is_incomplete_type(Type *ty) {
  return ty->kind != TY_VLA && type_size(ty) < 0;
}

static Initializer *new_initializer(Type *ty, bool is_flexible) {
  Initializer *init = calloc(1, sizeof(Initializer));
  init->ty = ty;

  if (ty->kind == TY_ARRAY) {
    if (is_flexible && type_size(ty) < 0) {
      init->is_flexible = true;
      return init;
    }

    init->children = calloc(ty->array.len, sizeof(Initializer *));
    for (int i = 0; i < ty->array.len; i++)
      init->children[i] = new_initializer(ty->array.elem, false);
    return init;
  }

  if (is_agg_type(ty)) {
    Record *record = ty->record;
    // Count the number of struct members.
    int len = 0;
    for (Member *mem = record->members; mem; mem = mem->next)
      len++;

    init->children = calloc(len, sizeof(Initializer *));

    for (Member *mem = record->members; mem; mem = mem->next) {
      if (is_flexible && record->is_flexible && !mem->next) {
        Initializer *child = calloc(1, sizeof(Initializer));
        child->ty = mem->ty;
        child->is_flexible = true;
        init->children[mem->idx] = child;
      } else {
        init->children[mem->idx] = new_initializer(mem->ty, false);
      }
    }
    return init;
  }

  return init;
}

static Initializer *new_string_literal_initializer(Type *ty, char *lit,
                                                   Token *tok) {
  Initializer *init = new_initializer(ty, false);
  size_t len = ty->array.len;
  assert(len);
  switch (type_size(init->ty->array.elem)) {
  case 1: {
    char *str = lit;
    for (size_t i = 0; i < len; i++)
      init->children[i]->expr = new_num(str[i], tok);
    break;
  }
  case 2: {
    uint16_t *str = (uint16_t *)lit;
    for (size_t i = 0; i < len; i++)
      init->children[i]->expr = new_num(str[i], tok);
    break;
  }
  case 4: {
    uint32_t *str = (uint32_t *)lit;
    for (size_t i = 0; i < len; i++)
      init->children[i]->expr = new_num(str[i], tok);
    break;
  }
  default:
    unreachable();
  }

  return init;
}

static Obj *new_var(char *name, Type *ty, ObjKind kind) {
  Obj *var = calloc(1, sizeof(Obj));
  var->name = name;
  var->ty = ty;
  var->align = type_align(ty);
  var->kind = kind;
  return var;
}

static Obj *new_lvar(Parser *p, char *name, Type *ty) {
  Obj *var = new_var(name, ty, OBJ_LOCAL);
  // Temporaries parsed outside functions are not owned by any function.
  if (p->fn)
    obj_array_push(&p->fn->obj->fn->locals, var);
  if (name && *name)
    push_scope(p, name)->var = var;
  return var;
}

// create a static gloabl definition variable
static Obj *new_gvar(Parser *p, char *name, Type *ty) {
  Obj *var = new_var(name, ty, OBJ_GLOBAL);
  var->next = p->tu->globals;
  // Anonymous and block-scope objects have no C linkage.
  var->linkage = LINK_NONE;
  var->is_definition = true;
  var->init = NULL;
  p->tu->globals = var;
  return var;
}

static char *new_unique_name(Parser *p) {
  return format(".L..%d", p->unique_id++);
}

static Obj *new_anon_gvar(Parser *p, Type *ty) {
  return new_gvar(p, new_unique_name(p), ty);
}

static Obj *new_string_literal(Parser *p, char *str, Type *ty, Token *tok) {
  Obj *var = new_anon_gvar(p, ty);
  var->init = new_string_literal_initializer(ty, str, tok);
  return var;
}

static char *get_ident(Token *tok) {
  if (tok->kind != TK_IDENT)
    error_tok(tok, "expected an identifier");
  return strndup(tok->loc, tok->len);
}

static Type *find_typedef(Parser *p, Token *tok) {
  if (tok->kind == TK_IDENT) {
    VarScope *sc = lookup_var(p, tok);
    if (sc)
      return sc->type_def;
  }
  return NULL;
}

static void push_tag_scope(Parser *p, Token *tok, Type *ty) {
  hashmap_put2(&p->scope->tags, tok->loc, tok->len, ty);
}

static int consume_quals(Parser *p) {
  int quals = 0;
  for (;;) {
    if (consume(p, TK_CONST))
      quals |= QUAL_CONST;
    else if (consume(p, TK_VOLATILE))
      quals |= QUAL_VOLATILE;
    else if (consume(p, TK_RESTRICT))
      quals |= QUAL_RESTRICT;
    else
      return quals;
  }
}

// declspec = ("void" | "_Bool" | "char" | "short" | "int" | "long"
//             | "typedef" | "static" | "extern" | "inline"
//             | "_Thread_local" | "__thread"
//             | "signed" | "unsigned"
//             | struct-decl | union-decl | typedef-name
//             | enum-specifier | typeof-specifier
//             | "const" | "volatile" | "auto" | "register" | "restrict"
//             | "__restrict" | "__restrict__" | "_Noreturn")+
//
// The order of typenames in a type-specifier doesn't matter. For
// example, `int long static` means the same as `static long int`.
// That can also be written as `static long` because you can omit
// `int` if `long` or `short` are specified. However, something like
// `char int` is not a valid type specifier. We have to accept only a
// limited combinations of the typenames.
//
// In this function, we count the number of occurrences of each typename
// while keeping the "current" type object that the typenames up
// until that point represent. When we reach a non-typename token,
// we returns the current type object.
static Type *declspec(Parser *p, VarAttr *attr) {
  // We use a single integer as counters for all typenames.
  // For example, bits 0 and 1 represents how many times we saw the
  // keyword "void" so far. With this, we can use a switch statement
  // as you can see below.
  enum {
    VOID = 1 << 0,
    BOOL = 1 << 2,
    CHAR = 1 << 4,
    SHORT = 1 << 6,
    INT = 1 << 8,
    LONG = 1 << 10,
    FLOAT = 1 << 12,
    DOUBLE = 1 << 14,
    OTHER = 1 << 16,
    SIGNED = 1 << 17,
    UNSIGNED = 1 << 18,
  };

  Type *ty = ty_int;
  int counter = 0;
  int quals = 0;
  bool is_atomic = false;

  while (is_typename(p, peek(p))) {
    Token *tok = peek(p);

    if (tok->kind == TK___ATTRIBUTE__) {
      attribute_list(p, copy_type(ty), false);
      continue;
    }

    // Handle storage class specifiers.
    if (tok->kind == TK_TYPEDEF || tok->kind == TK_STATIC ||
        tok->kind == TK_EXTERN || tok->kind == TK_INLINE ||
        tok->kind == TK_THREAD_LOCAL) {
      if (!attr)
        error_tok(tok,
                  "storage class specifier is not allowed in this context");

      if (tok->kind == TK_TYPEDEF)
        attr->is_typedef = true;
      else if (tok->kind == TK_STATIC)
        attr->is_static = true;
      else if (tok->kind == TK_EXTERN)
        attr->is_extern = true;
      else if (tok->kind == TK_INLINE)
        attr->is_inline = true;
      else
        attr->is_tls = true;

      if (attr->is_typedef &&
          attr->is_static + attr->is_extern + attr->is_inline + attr->is_tls >
              1)
        error_tok(tok, "typedef may not be used together with static,"
                       " extern, inline, __thread or _Thread_local");
      advance(p);
      continue;
    }

    int q = consume_quals(p);
    if (q) {
      quals |= q;
      continue;
    }

    // These keywords are recognized but ignored.
    if (consume(p, TK_AUTO) || consume(p, TK_REGISTER) ||
        consume(p, TK__NORETURN))
      continue;

    if (tok->kind == TK__ATOMIC) {
      advance(p);
      if (consume(p, TK_LPAREN)) {
        Type *inner = typename(p);
        expect(p, TK_RPAREN);
        if (is_agg_type(inner))
          error_tok(peek(p),
                    "Unsupported feature: atomic aggregate declaration");
        if (inner->quals || inner->kind == TY_ARRAY || inner->kind == TY_VLA ||
            inner->kind == TY_FUNC || inner->kind == TY_ATOMIC ||
            inner->kind == TY_VOID)
          error_tok(tok, "invalid atomic type");
        if (counter)
          error_tok(tok, "invalid type");
        counter += OTHER;
        ty = atomic_of(inner);
      } else {
        is_atomic = true;
      }
      continue;
    }

    if (tok->kind == TK_ALIGNAS) {
      if (!attr)
        error_tok(tok, "_Alignas is not allowed in this context");
      advance(p);
      expect(p, TK_LPAREN);

      if (is_typename(p, peek(p)))
        attr->align = type_align(typename(p));
      else
        attr->align = const_expr(p);
      expect(p, TK_RPAREN);
      continue;
    }

    // Handle user-defined types.
    Type *ty2 = find_typedef(p, tok);
    if (tok->kind == TK_STRUCT || tok->kind == TK_UNION ||
        tok->kind == TK_ENUM || tok->kind == TK_TYPEOF || ty2) {
      if (counter)
        break;

      if (tok->kind == TK_STRUCT) {
        advance(p);
        ty = struct_decl(p);
      } else if (tok->kind == TK_UNION) {
        advance(p);
        ty = union_decl(p);
      } else if (tok->kind == TK_ENUM) {
        advance(p);
        ty = enum_specifier(p);
      } else if (tok->kind == TK_TYPEOF) {
        advance(p);
        ty = typeof_specifier(p);
      } else {
        ty = ty2;
        advance(p);
      }
      counter += OTHER;
      continue;
    }

    // Handle built-in types.
    if (tok->kind == TK_VOID)
      counter += VOID;
    else if (tok->kind == TK_BOOL)
      counter += BOOL;
    else if (tok->kind == TK_CHAR)
      counter += CHAR;
    else if (tok->kind == TK_SHORT)
      counter += SHORT;
    else if (tok->kind == TK_INT)
      counter += INT;
    else if (tok->kind == TK_LONG)
      counter += LONG;
    else if (tok->kind == TK_FLOAT)
      counter += FLOAT;
    else if (tok->kind == TK_DOUBLE)
      counter += DOUBLE;
    else if (tok->kind == TK_SIGNED)
      counter |= SIGNED;
    else if (tok->kind == TK_UNSIGNED)
      counter |= UNSIGNED;
    else
      unreachable();

    switch (counter) {
    case VOID:
      ty = ty_void;
      break;
    case BOOL:
      ty = ty_bool;
      break;
    case CHAR:
      ty = ty_char;
      break;
    case SIGNED + CHAR:
      ty = ty_schar;
      break;
    case UNSIGNED + CHAR:
      ty = ty_uchar;
      break;
    case SHORT:
    case SHORT + INT:
    case SIGNED + SHORT:
    case SIGNED + SHORT + INT:
      ty = ty_short;
      break;
    case UNSIGNED + SHORT:
    case UNSIGNED + SHORT + INT:
      ty = ty_ushort;
      break;
    case INT:
    case SIGNED:
    case SIGNED + INT:
      ty = ty_int;
      break;
    case UNSIGNED:
    case UNSIGNED + INT:
      ty = ty_uint;
      break;
    case LONG:
    case LONG + INT:
    case SIGNED + LONG:
    case SIGNED + LONG + INT:
      ty = ty_long;
      break;
    case LONG + LONG:
    case LONG + LONG + INT:
    case SIGNED + LONG + LONG:
    case SIGNED + LONG + LONG + INT:
      ty = ty_llong;
      break;
    case UNSIGNED + LONG:
    case UNSIGNED + LONG + INT:
      ty = ty_ulong;
      break;
    case UNSIGNED + LONG + LONG:
    case UNSIGNED + LONG + LONG + INT:
      ty = ty_ullong;
      break;
    case FLOAT:
      ty = ty_float;
      break;
    case DOUBLE:
      ty = ty_double;
      break;
    case LONG + DOUBLE:
      ty = ty_ldouble;
      break;
    default:
      error_tok(tok, "invalid type");
    }

    advance(p);
  }

  if (is_atomic && is_agg_type(ty))
    error_tok(peek(p), "Unsupported feature: atomic aggregate declaration");
  ty = qualify_type(ty, quals);
  if (is_atomic)
    ty = atomic_of(ty);
  return ty;
}

// func-params = ("void" | param ("," param)* ("," "...")?)? ")"
// param       = declspec declarator attribute
static Declarator func_params(Parser *p, Type *ty) {
  if (check(p, TK_VOID) && lookahead(p, 1)->kind == TK_RPAREN) {
    advance(p);
    advance(p);
    return (Declarator){
        .ty = func_type(ty, NULL, 0, FUNC_FIXED),
    };
  }

  TypeArray param_types = {};
  ParamDeclArray param_decls = {};
  bool is_variadic = false;

  while (!check(p, TK_RPAREN)) {
    if (param_types.len > 0)
      expect(p, TK_COMMA);

    if (check(p, TK_ELLIPSIS)) {
      is_variadic = true;
      advance(p);
      break;
    }

    Type *ty2 = declspec(p, NULL);
    Declarator param = declarator(p, ty2);
    if (check(p, TK___ATTRIBUTE__)) {
      param.ty = copy_type(param.ty);
      attribute_list(p, param.ty, false);
      continue;
    }

    type_array_push(&param_types, type_decay(param.ty));
    ParamDecl pd = {.name = param.name, .name_pos = param.name_pos};
    param_decl_array_push(&param_decls, pd);
  }

  FuncKind func_kind = is_variadic           ? FUNC_VARIADIC
                       : param_types.len > 0 ? FUNC_FIXED
                                             : FUNC_NO_PROTO;
  ty = func_type(ty, param_types.data, param_types.len, func_kind);
  expect(p, TK_RPAREN);
  return (Declarator){.ty = ty, .params = param_decls};
}

// array-dimensions = ("static" | type-qualifier)* [expr]? "]"
// type-suffix
static Declarator array_dimensions(Parser *p, Declarator decl) {
  int quals = 0;
  for (;;) {
    if (consume(p, TK_STATIC))
      continue;
    int q = consume_quals(p);
    if (!q)
      break;
    quals |= q;
  }

  if (consume(p, TK_RBRACKET)) {
    Declarator base = type_suffix(p, decl);
    Type *ty = array_of(base.ty, -1);
    ty->quals = quals;
    return (Declarator){.ty = ty};
  }

  Node *expr = conditional(p);
  expect(p, TK_RBRACKET);
  Declarator base = type_suffix(p, decl);
  Type *ty = base.ty;

  Type *arr;
  if (ty->kind == TY_VLA || !is_const_expr(expr))
    arr = vla_of(ty, expr);
  else
    arr = array_of(ty, eval(expr));
  arr->quals = quals;
  return (Declarator){.ty = arr};
}

// type-suffix = "(" func-params
//             | "[" array-dimensions
//             | ε
static Declarator type_suffix(Parser *p, Declarator decl) {
  if (consume(p, TK_LPAREN))
    return func_params(p, decl.ty);

  if (consume(p, TK_LBRACKET))
    return array_dimensions(p, decl);

  return decl;
}

// pointers = ("*" (type-qualifier)*)*
static Type *pointers(Parser *p, Type *ty) {
  while (consume(p, TK_STAR)) {
    ty = pointer_to(ty);
    int quals = 0;
    bool is_atomic = false;
    for (;;) {
      int q = consume_quals(p);
      bool atomic = consume(p, TK__ATOMIC);
      if (!q && !atomic)
        break;
      quals |= q;
      is_atomic |= atomic;
    }
    ty = qualify_type(ty, quals);
    if (is_atomic)
      ty = atomic_of(ty);
  }
  return ty;
}

// declarator = pointers ("(" ident ")" | "(" declarator ")" | ident)
// type-suffix
static Declarator declarator_inner(Parser *p, Declarator decl) {
  Type *base_ty = decl.ty;
  Type *ty = pointers(p, base_ty);
  if (ty != base_ty)
    decl.params = (ParamDeclArray){};
  decl.ty = ty;

  if (check(p, TK_LPAREN)) {
    Token *start = peek(p);
    Type dummy = {};
    p->tok = start + 1;
    declarator_inner(p, (Declarator){.ty = &dummy});
    expect(p, TK_RPAREN);
    Declarator outer = type_suffix(p, decl);
    // Reparse the inner declarator for its type; only the cursor rewinds.
    Token *after = peek(p);
    p->tok = start + 1;
    Declarator result = declarator_inner(p, outer);
    p->tok = after;
    return result;
  }

  Token *name = NULL;
  Token *name_pos = peek(p);

  if (check(p, TK_IDENT))
    name = advance(p);

  Declarator result = type_suffix(p, decl);
  result.name = name;
  result.name_pos = name_pos;
  return result;
}

static Declarator declarator(Parser *p, Type *ty) {
  return declarator_inner(p, (Declarator){.ty = ty});
}

// abstract-declarator = pointers ("(" abstract-declarator ")")? type-suffix
static Type *abstract_declarator(Parser *p, Type *ty) {
  ty = pointers(p, ty);

  if (check(p, TK_LPAREN)) {
    Token *start = peek(p);
    Type dummy = {};
    p->tok = start + 1;
    abstract_declarator(p, &dummy);
    expect(p, TK_RPAREN);
    ty = type_suffix(p, (Declarator){.ty = ty}).ty;
    // Reparse the inner declarator for its type; only the cursor rewinds.
    Token *after = peek(p);
    p->tok = start + 1;
    Type *result = abstract_declarator(p, ty);
    p->tok = after;
    return result;
  }

  return type_suffix(p, (Declarator){.ty = ty}).ty;
}

// type-name = declspec abstract-declarator
static Type *typename(Parser *p) {
  Type *ty = declspec(p, NULL);
  return abstract_declarator(p, ty);
}

static bool is_end(Parser *p) {
  return check(p, TK_RBRACE) ||
         (check(p, TK_COMMA) && lookahead(p, 1)->kind == TK_RBRACE);
}

static bool consume_end(Parser *p) {
  if (consume(p, TK_RBRACE))
    return true;

  if (check(p, TK_COMMA) && lookahead(p, 1)->kind == TK_RBRACE) {
    advance(p);
    advance(p);
    return true;
  }

  return false;
}

// enum-specifier = ident? "{" enum-list? "}"
//                | ident ("{" enum-list? "}")?
//
// enum-list      = ident ("=" num)? ("," ident ("=" num)?)* ","?
static Type *enum_specifier(Parser *p) {
  // Read an enum tag.
  Token *tag = NULL;
  if (check(p, TK_IDENT))
    tag = advance(p);

  if (tag && !check(p, TK_LBRACE)) {
    Type *ty = find_tag(p, tag);
    if (!ty)
      error_tok(tag, "unknown enum type");
    if (ty->kind != TY_ENUM)
      error_tok(tag, "not an enum tag");
    if (!ty->enumeration->integer_ty)
      error_tok(tag, "incomplete enum type");
    return ty;
  }

  if (tag) {
    Type *existing = lookup_current_tag(p, tag);
    if (existing) {
      if (existing->kind != TY_ENUM)
        error_tok(tag, "not an enum tag");
      error_tok(tag, "redefinition of enum %.*s", tag->len, tag->loc);
    }
  }

  Type *ty = enum_type();
  ty->enumeration->tag = tag;
  if (tag)
    push_tag_scope(p, tag, ty);

  expect(p, TK_LBRACE);

  // Read an enum-list.
  int i = 0;
  int val = 0;
  while (!consume_end(p)) {
    if (i++ > 0)
      expect(p, TK_COMMA);

    char *name = get_ident(peek(p));
    advance(p);

    if (consume(p, TK_ASSIGN))
      val = const_expr(p);

    VarScope *sc = push_scope(p, name);
    sc->enum_ty = ty;
    sc->enum_val = val++;
  }

  ty->enumeration->integer_ty = ty_int;
  return ty;
}

// typeof-specifier = "(" (expr | typename) ")"
static Type *typeof_specifier(Parser *p) {
  expect(p, TK_LPAREN);

  Type *ty;
  if (is_typename(p, peek(p))) {
    ty = typename(p);
  } else {
    Node *node = expr(p);
    ty = node->ty;
  }
  expect(p, TK_RPAREN);
  return ty;
}

// Generate code for computing a VLA size.
static void compute_vla_size(Parser *p, Node *seq, Type *ty, Token *tok) {
  switch (ty->kind) {
  case TY_PTR:
    compute_vla_size(p, seq, ty->ptr.base, tok);
    return;
  case TY_ARRAY:
    compute_vla_size(p, seq, ty->array.elem, tok);
    return;
  case TY_ATOMIC:
    compute_vla_size(p, seq, ty->atomic.value, tok);
    return;
  case TY_VLA:
    break;
  default:
    return;
  }

  Type *elem = ty->vla.elem;
  compute_vla_size(p, seq, elem, tok);

  Node *base_sz;
  if (elem->kind == TY_VLA)
    base_sz = new_var_node(elem->vla.size, tok);
  else
    base_sz = new_num(type_size(elem), tok);

  ty->vla.size = new_lvar(p, "", ty_ulong);
  Node *expr = new_binary(ND_ASSIGN, new_var_node(ty->vla.size, tok),
                          new_binary(ND_MUL, ty->vla.len, base_sz, tok), tok);
  seq_add_node(seq, expr);
}

static Node *sizeof_type(Parser *p, Type *ty, Token *tok) {
  if (ty->kind != TY_VLA)
    return new_ulong(type_size(ty), tok);

  if (ty->vla.size)
    return new_var_node(ty->vla.size, tok);

  Node *seq = new_seq(tok);
  compute_vla_size(p, seq, ty, tok);
  Node *rhs = new_var_node(ty->vla.size, tok);
  seq_add_node(seq, rhs);
  sema_expr(seq);
  return seq;
}

static Node *new_alloca(Node *sz) { return new_unary(ND_ALLOCA, sz, sz->tok); }

// (asm-labels | attribute)*
static void after_declaration(Parser *p, Obj *var) {
  while (true) {
    if (consume(p, TK_ASM)) {
      parse_asm_label(p, var);
      continue;
    } else if (check(p, TK___ATTRIBUTE__)) {
      var->ty = copy_type(var->ty);
      attribute_list(p, var->ty, false);
      continue;
    }
    break;
  }
}

// declaration = declspec (declarator ("=" expr)? ("," declarator ("="
// declaration = declspec declarator ("," declarator)* ";"
// When is_global is true, object declarators produce global variables.
// When false (inside a function body), they produce locals/VLAs/static-locals.
static Node *declaration(Parser *p, Type *basety, VarAttr *attr,
                         bool is_global) {
  Node head = {};
  Node *cur = &head;
  bool first = true;

  while (!check(p, TK_SEMICOLON)) {
    if (!first)
      expect(p, TK_COMMA);
    first = false;

    Declarator decl = declarator(p, basety);
    Type *ty = decl.ty;
    if (!decl.name)
      error_tok(decl.name_pos, "name omitted");

    if (ty->kind == TY_FUNC) {
      if (!is_global && attr && attr->is_static)
        error_tok(decl.name,
                  "static function declaration is not allowed in block scope");
      if (!parse_func_decl(p, attr, &decl)) {
        // Function definition — body already consumed, no trailing ';'.
        if (!is_global)
          error_tok(peek(p),
                    "function definition is not allowed in this context");
        Node *node = new_node(ND_BLOCK, peek(p));
        node->body = head.next;
        return node;
      }
      continue;
    }
    // variables
    if (unwrap_atomic(ty)->kind == TY_VOID)
      error_tok(peek(p), "variable declared void");

    if (attr && attr->is_inline)
      error_tok(peek(p), "'inline' can only appear on functions");

    if (is_global || (attr && attr->is_extern)) {
      parse_gvar_decl(p, attr, &decl, is_global);
      continue;
    }

    if (attr && attr->is_static) {
      // static local variable
      // it will modify the name to anonymous name, that's differet from
      // parse_gvar_decl so we should not put this logic into parse_gvar_decl
      char *name = get_ident(decl.name);
      Obj *var = new_anon_gvar(p, ty);
      after_declaration(p, var);
      bind_var(p, decl.name, name, var);
      if (consume(p, TK_ASSIGN))
        gvar_initializer(p, var);
      continue;
    }

    // Generate code for computing a VLA size. Needed even when ty
    // is not VLA because it may be a pointer to VLA
    // (e.g. int (*foo)[n][m] where n and m are variables.)
    Node *seq = new_seq(peek(p));
    compute_vla_size(p, seq, ty, peek(p));
    sema_expr(seq);
    cur = cur->next = new_expr_stmt(seq, peek(p));

    if (ty->kind == TY_VLA) {
      if (check(p, TK_ASSIGN))
        error_tok(peek(p), "variable-sized object may not be initialized");

      Obj *var = new_lvar(p, get_ident(decl.name), ty);
      after_declaration(p, var);
      Token *name_tok = decl.name;
      Node *expr = new_binary(ND_ASSIGN, new_vla_ptr(var, name_tok),
                              new_alloca(new_var_node(ty->vla.size, name_tok)),
                              name_tok);
      cur = cur->next = new_expr_stmt(expr, name_tok);
      continue;
    }

    Obj *var = new_lvar(p, get_ident(decl.name), ty);
    after_declaration(p, var);
    if (attr && attr->align)
      var->align = attr->align;

    if (consume(p, TK_ASSIGN)) {
      Node *expr = lvar_initializer(p, var);
      cur = cur->next = new_expr_stmt(expr, peek(p));
    }

    if (type_size(var->ty) < 0)
      error_tok(decl.name, "variable has incomplete type");
    if (unwrap_atomic(var->ty)->kind == TY_VOID)
      error_tok(decl.name, "variable declared void");
  }

  Node *node = new_node(ND_BLOCK, peek(p));
  node->body = head.next;
  expect(p, TK_SEMICOLON);
  return node;
}

static void skip_excess_element(Parser *p) {
  if (consume(p, TK_LBRACE)) {
    skip_excess_element(p);
    expect(p, TK_RBRACE);
    return;
  }

  assign(p);
}

// string-initializer = string-literal
static void string_initializer(Parser *p, Initializer *init) {
  Token *tok = peek(p);
  if (init->is_flexible)
    *init = *new_initializer(
        array_of(init->ty->array.elem, tok->literal->ty->array.len), false);

  int len = MIN(init->ty->array.len, tok->literal->ty->array.len);

  switch (type_size(init->ty->array.elem)) {
  case 1: {
    char *str = tok->literal->str;
    for (int i = 0; i < len; i++)
      init->children[i]->expr =
          sema_assign_convert(init->ty->array.elem, new_num(str[i], tok));
    break;
  }
  case 2: {
    uint16_t *str = (uint16_t *)tok->literal->str;
    for (int i = 0; i < len; i++)
      init->children[i]->expr =
          sema_assign_convert(init->ty->array.elem, new_num(str[i], tok));
    break;
  }
  case 4: {
    uint32_t *str = (uint32_t *)tok->literal->str;
    for (int i = 0; i < len; i++)
      init->children[i]->expr =
          sema_assign_convert(init->ty->array.elem, new_num(str[i], tok));
    break;
  }
  default:
    unreachable();
  }

  advance(p);
}

// array-designator = "[" const-expr "]"
//
// C99 added the designated initializer to the language, which allows
// programmers to move the "cursor" of an initializer to any element.
// The syntax looks like this:
//
//   int x[10] = { 1, 2, [5]=3, 4, 5, 6, 7 };
//
// `[5]` moves the cursor to the 5th element, so the 5th element of x
// is set to 3. Initialization then continues forward in order, so
// 6th, 7th, 8th and 9th elements are initialized with 4, 5, 6 and 7,
// respectively. Unspecified elements (in this case, 3rd and 4th
// elements) are initialized with zero.
//
// Nesting is allowed, so the following initializer is valid:
//
//   int x[5][10] = { [5][8]=1, 2, 3 };
//
// It sets x[5][8], x[5][9] and x[6][0] to 1, 2 and 3, respectively.
//
// Use `.fieldname` to move the cursor for a struct initializer. E.g.
//
//   struct { int a, b, c; } x = { .c=5 };
//
// The above initializer sets x.c to 5.
static void array_designator(Parser *p, Type *ty, int *begin, int *end) {
  advance(p);
  *begin = const_expr(p);
  if (*begin >= ty->array.len)
    error_tok(peek(p), "array designator index exceeds array bounds");

  if (consume(p, TK_ELLIPSIS)) {
    *end = const_expr(p);
    if (*end >= ty->array.len)
      error_tok(peek(p), "array designator index exceeds array bounds");
    if (*end < *begin)
      error_tok(peek(p), "array designator range [%d, %d] is empty", *begin,
                *end);
  } else {
    *end = *begin;
  }

  expect(p, TK_RBRACKET);
}

// struct-designator = "." ident
static Member *struct_designator(Parser *p, Type *ty) {
  Token *start = expect(p, TK_DOT);
  if (!check(p, TK_IDENT))
    error_tok(peek(p), "expected a field designator");
  Token *tok = peek(p);

  for (Member *mem = ty->record->members; mem; mem = mem->next) {
    // Anonymous struct member
    if (mem->ty->kind == TY_STRUCT && !mem->name) {
      if (get_struct_member(mem->ty, tok)) {
        p->tok = start;
        return mem;
      }
      continue;
    }

    // Regular struct member
    if (mem->name->len == tok->len &&
        !strncmp(mem->name->loc, tok->loc, tok->len)) {
      advance(p);
      return mem;
    }
  }

  error_tok(tok, "struct has no such member");
}

// designation = ("[" const-expr "]" | "." ident)* "="? initializer
static void designation(Parser *p, Initializer *init) {
  if (check(p, TK_LBRACKET)) {
    if (init->ty->kind != TY_ARRAY)
      error_tok(peek(p), "array index in non-array initializer");

    int begin, end;
    array_designator(p, init->ty, &begin, &end);

    Token *after = peek(p);
    for (int i = begin; i <= end; i++) {
      p->tok = after;
      designation(p, init->children[i]);
    }
    array_initializer2(p, init, begin + 1);
    return;
  }

  if (check(p, TK_DOT) && init->ty->kind == TY_STRUCT) {
    Member *mem = struct_designator(p, init->ty);
    designation(p, init->children[mem->idx]);
    init->expr = NULL;
    struct_initializer2(p, init, mem->next);
    return;
  }

  if (check(p, TK_DOT) && init->ty->kind == TY_UNION) {
    Member *mem = struct_designator(p, init->ty);
    init->mem = mem;
    designation(p, init->children[mem->idx]);
    return;
  }

  if (check(p, TK_DOT))
    error_tok(peek(p), "field name not in struct or union initializer");

  consume(p, TK_ASSIGN);
  initializer2(p, init);
}

// An array length can be omitted if an array has an initializer
// (e.g. `int x[] = {1,2,3}`). If it's omitted, count the number
// of initializer elements.
static int count_array_init_elements(Parser *p, Type *ty) {
  Token *start = peek(p);
  bool first = true;
  Initializer *dummy = new_initializer(ty->array.elem, true);

  int i = 0, max = 0;

  while (!consume_end(p)) {
    if (!first)
      expect(p, TK_COMMA);
    first = false;

    if (consume(p, TK_LBRACKET)) {
      i = const_expr(p);
      if (consume(p, TK_ELLIPSIS))
        i = const_expr(p);
      expect(p, TK_RBRACKET);
      designation(p, dummy);
    } else {
      initializer2(p, dummy);
    }

    i++;
    max = MAX(max, i);
  }
  // Counting is speculative; restore only the cursor position.
  p->tok = start;
  return max;
}

// array-initializer1 = "{" initializer ("," initializer)* ","? "}"
static void array_initializer1(Parser *p, Initializer *init) {
  expect(p, TK_LBRACE);

  if (init->is_flexible) {
    int len = count_array_init_elements(p, init->ty);
    *init = *new_initializer(array_of(init->ty->array.elem, len), false);
  }

  bool first = true;

  if (init->is_flexible) {
    int len = count_array_init_elements(p, init->ty);
    *init = *new_initializer(array_of(init->ty->array.elem, len), false);
  }

  for (int i = 0; !consume_end(p); i++) {
    if (!first)
      expect(p, TK_COMMA);
    first = false;

    if (check(p, TK_LBRACKET)) {
      int begin, end;
      array_designator(p, init->ty, &begin, &end);

      Token *after = peek(p);
      for (int j = begin; j <= end; j++) {
        p->tok = after;
        designation(p, init->children[j]);
      }
      i = end;
      continue;
    }

    if (i < init->ty->array.len)
      initializer2(p, init->children[i]);
    else
      skip_excess_element(p);
  }
}

// array-initializer2 = initializer ("," initializer)*
static void array_initializer2(Parser *p, Initializer *init, int i) {
  if (init->is_flexible) {
    int len = count_array_init_elements(p, init->ty);
    *init = *new_initializer(array_of(init->ty->array.elem, len), false);
  }

  for (; i < init->ty->array.len && !is_end(p); i++) {
    Token *start = peek(p);
    if (i > 0)
      expect(p, TK_COMMA);

    // Rewind comma so the caller's expect(",") can consume it naturally.
    if (check(p, TK_COMMA) && (lookahead(p, 1)->kind == TK_LBRACKET ||
                               lookahead(p, 1)->kind == TK_DOT)) {
      return;
    }

    if (check(p, TK_LBRACKET) || check(p, TK_DOT)) {
      p->tok = start;
      return;
    }

    initializer2(p, init->children[i]);
  }
}

// struct-initializer1 = "{" initializer ("," initializer)* ","? "}"
static void struct_initializer1(Parser *p, Initializer *init) {
  expect(p, TK_LBRACE);

  Member *mem = init->ty->record->members;
  bool first = true;

  while (!consume_end(p)) {
    if (!first)
      expect(p, TK_COMMA);
    first = false;

    if (check(p, TK_DOT)) {
      mem = struct_designator(p, init->ty);
      designation(p, init->children[mem->idx]);
      mem = mem->next;
      continue;
    }

    if (mem) {
      initializer2(p, init->children[mem->idx]);
      mem = mem->next;
    } else {
      skip_excess_element(p);
    }
  }
}

// struct-initializer2 = initializer ("," initializer)*
static void struct_initializer2(Parser *p, Initializer *init, Member *mem) {
  bool first = true;

  for (; mem && !is_end(p); mem = mem->next) {
    Token *start = peek(p);

    if (!first)
      expect(p, TK_COMMA);
    first = false;

    // When called from designation after a nested designated initializer
    // (e.g. .s.i = 2, .s.u.v = 1), the comma may already be at `tok`.
    // Rewind so the caller's expect(",") can consume it naturally.
    if (check(p, TK_COMMA) && (lookahead(p, 1)->kind == TK_LBRACKET ||
                               lookahead(p, 1)->kind == TK_DOT)) {
      return;
    }

    if (check(p, TK_LBRACKET) || check(p, TK_DOT)) {
      p->tok = start;
      return;
    }

    initializer2(p, init->children[mem->idx]);
  }
}

static void union_initializer(Parser *p, Initializer *init) {
  // Unlike structs, union initializers take only one initializer,
  // and that initializes the first union member by default.
  // You can initialize other member using a designated initializer.
  if (check(p, TK_LBRACE) && lookahead(p, 1)->kind == TK_DOT) {
    advance(p);
    Member *mem = struct_designator(p, init->ty);
    init->mem = mem;
    designation(p, init->children[mem->idx]);
    expect(p, TK_RBRACE);
    return;
  }

  init->mem = init->ty->record->members;

  if (consume(p, TK_LBRACE)) {
    initializer2(p, init->children[0]);
    consume(p, TK_COMMA);
    expect(p, TK_RBRACE);
  } else {
    initializer2(p, init->children[0]);
  }
}

// initializer = string-initializer | array-initializer
//             | struct-initializer | union-initializer
//             | assign
static void initializer2(Parser *p, Initializer *init) {
  if (init->ty->kind == TY_ARRAY && check(p, TK_STR)) {
    string_initializer(p, init);
    return;
  }

  if (init->ty->kind == TY_ARRAY) {
    if (check(p, TK_LBRACE))
      array_initializer1(p, init);
    else
      array_initializer2(p, init, 0);
    return;
  }

  if (is_agg_type(init->ty) && !check(p, TK_LBRACE)) {
    // A struct or union can be initialized with an expression of a compatible
    // type. E.g. `struct T x = y;` where y has type `struct T`.
    Token *start = peek(p);
    Node *expr = sema_value(assign(p));
    if (is_compatible_unqualified(init->ty, expr->ty)) {
      init->expr = sema_assign_convert(init->ty, expr);
      return;
    }

    // Fall back to brace-elided member-wise initialization; only position is
    // rewound.
    p->tok = start;
  }

  if (init->ty->kind == TY_STRUCT) {
    if (check(p, TK_LBRACE))
      struct_initializer1(p, init);
    else
      struct_initializer2(p, init, init->ty->record->members);
    return;
  }

  if (init->ty->kind == TY_UNION) {
    union_initializer(p, init);
    return;
  }

  if (consume(p, TK_LBRACE)) {
    // An initializer for a scalar variable can be surrounded by
    // braces. E.g. `int x = {3};`. Handle that case.
    initializer2(p, init);
    expect(p, TK_RBRACE);
    return;
  }

  init->expr = sema_assign_convert(init->ty, assign(p));
}

static bool is_char_type(Type *ty) {
  return ty->kind == TY_CHAR || ty->kind == TY_SCHAR || ty->kind == TY_UCHAR;
}

static Type *copy_struct_type(Type *ty) {
  Record *original = ty->record->origin ? ty->record->origin : ty->record;
  ty = copy_type(ty);

  Record *record = calloc(1, sizeof(Record));
  *record = *ty->record;
  record->origin = original;
  Member head = {};
  Member *cur = &head;
  for (Member *mem = record->members; mem; mem = mem->next) {
    Member *m = calloc(1, sizeof(Member));
    *m = *mem;
    cur = cur->next = m;
  }

  record->members = head.next;
  ty->record = record;
  return ty;
}

static Initializer *initializer(Parser *p, Type *ty, Type **new_ty) {
  Initializer *init = new_initializer(ty, true);

  if (ty->kind == TY_ARRAY && is_char_type(ty->array.elem) &&
      check(p, TK_LBRACE) && lookahead(p, 1)->kind == TK_STR) {
    // special string initializer: char v[] = { "str" }; -> char v[] = "str";
    advance(p);
    string_initializer(p, init);
    consume_end(p);
    *new_ty = init->ty;
    return init;
  }

  if (is_agg_type(ty) && !check(p, TK_LBRACE))
    init->expr = sema_assign_convert(ty, assign(p));
  else
    initializer2(p, init);

  if (is_agg_type(ty) && ty->record->is_flexible) {
    ty = copy_struct_type(ty);

    Member *mem = ty->record->members;
    while (mem->next)
      mem = mem->next;
    mem->ty = init->children[mem->idx]->ty;
    ty->record->size += type_size(mem->ty);

    *new_ty = ty;
    return init;
  }

  *new_ty = init->ty;
  return init;
}

static Node *init_desg_expr(InitDesg *desg, Token *tok) {
  if (desg->var)
    return new_var_node(desg->var, tok);

  if (desg->member)
    return new_member_node(init_desg_expr(desg->next, tok), desg->member, tok);

  Node *lhs = init_desg_expr(desg->next, tok);
  Node *rhs = new_num(desg->idx, tok);
  return new_unary(ND_DEREF, new_binary(ND_ADD, lhs, rhs, tok), tok);
}

static void create_lvar_init(Node *seq, Initializer *init, Type *ty,
                             InitDesg *desg, Token *tok) {
  if (ty->kind == TY_ARRAY) {
    for (int i = 0; i < ty->array.len; i++) {
      InitDesg desg2 = {desg, i};
      create_lvar_init(seq, init->children[i], ty->array.elem, &desg2, tok);
    }
    return;
  }

  if (ty->kind == TY_STRUCT && !init->expr) {
    for (Member *mem = ty->record->members; mem; mem = mem->next) {
      InitDesg desg2 = {desg, 0, mem};
      create_lvar_init(seq, init->children[mem->idx], mem->ty, &desg2, tok);
    }
    return;
  }

  if (ty->kind == TY_UNION && !init->expr) {
    Member *mem = init->mem ? init->mem : ty->record->members;
    InitDesg desg2 = {desg, 0, mem};
    create_lvar_init(seq, init->children[mem->idx], mem->ty, &desg2, tok);
    return;
  }

  if (!init->expr) {
    return;
  }

  Node *lhs = init_desg_expr(desg, tok);
  Node *assign_expr = new_node(ND_ASSIGN, tok);
  assign_expr->lhs = lhs;
  assign_expr->rhs = init->expr;
  // Initialization is already converted and may target const objects.
  sema_init_assign(assign_expr);
  seq_add_node(seq, assign_expr);
  return;
}

// A variable definition with an initializer is a shorthand notation
// for a variable definition followed by assignments. This function
// generates assignment expressions for an initializer. For example,
// `int x[2][2] = {{6, 7}, {8, 9}}` is converted to the following
// expressions:
//
//   x[0][0] = 6;
//   x[0][1] = 7;
//   x[1][0] = 8;
//   x[1][1] = 9;
static Node *lvar_initializer(Parser *p, Obj *var) {
  Token *tok = peek(p);
  Initializer *init = initializer(p, var->ty, &var->ty);
  InitDesg desg = {NULL, 0, NULL, var};
  Node *lhs = NULL;
  if (var->ty->kind == TY_ARRAY || var->ty->kind == TY_VLA ||
      is_agg_type(var->ty)) {
    // If a partial initializer list is given, the standard requires
    // that unspecified elements are set to 0. Here, we simply
    // zero-initialize the entire memory region of a variable before
    // initializing it with user-supplied values.
    lhs = new_node(ND_MEMZERO, tok);
    lhs->var = var;
    sema_expr(lhs);
  }
  Node *seq = new_seq(tok);
  if (lhs) {
    seq_add_node(seq, lhs);
  }
  create_lvar_init(seq, init, var->ty, &desg, tok);
  sema_expr(seq);
  return seq;
}
// Initializers for global variables are evaluated at compile-time and
// embedded to .data section. This function serializes Initializer
// objects to a flat byte array. It is a compile error if an
// initializer list contains a non-constant expression.
static void gvar_initializer(Parser *p, Obj *var) {
  Initializer *init = initializer(p, var->ty, &var->ty);
  var->init = init;
}

// Returns true if a given token represents a type.
static bool is_typename(Parser *p, Token *tok) {
  switch (tok->kind) {
  case TK_VOID:
  case TK_BOOL:
  case TK_CHAR:
  case TK_SHORT:
  case TK_INT:
  case TK_LONG:
  case TK_STRUCT:
  case TK_UNION:
  case TK_TYPEDEF:
  case TK_ENUM:
  case TK_STATIC:
  case TK_EXTERN:
  case TK_ALIGNAS:
  case TK_SIGNED:
  case TK_UNSIGNED:
  case TK_CONST:
  case TK_VOLATILE:
  case TK_AUTO:
  case TK_REGISTER:
  case TK_RESTRICT:
  case TK__NORETURN:
  case TK_FLOAT:
  case TK_DOUBLE:
  case TK_TYPEOF:
  case TK_INLINE:
  case TK_THREAD_LOCAL:
  case TK__ATOMIC:
  case TK___ATTRIBUTE__:
    return true;
  }
  return find_typedef(p, tok);
}

// asm-stmt = "asm" ("volatile" | "inline")* "(" string-literal ")"
static Node *asm_stmt(Parser *p) {
  Token *tok = peek(p);
  Node *node = new_node(ND_ASM, tok);
  advance(p);

  while (check(p, TK_VOLATILE) || check(p, TK_INLINE))
    advance(p);

  expect(p, TK_LPAREN);
  Token *str = peek(p);
  if (!check(p, TK_STR) || !is_char_type(str->literal->ty->array.elem))
    error_tok(str, "expected string literal");
  node->asm_str = str->literal->str;
  advance(p);
  expect(p, TK_RPAREN);
  return node;
}

static void enter_control(Parser *p, ControlContext *ctx, Node *node) {
  ctx->prev = p->fn->control;
  ctx->node = node;
  p->fn->control = ctx;
}

static void leave_control(Parser *p, ControlContext *ctx) {
  p->fn->control = ctx->prev;
}

static Node *find_break_target(FunctionContext *fn) {
  return fn->control ? fn->control->node : NULL;
}

// Skip switches to find the nearest enclosing loop.
static Node *find_continue_target(FunctionContext *fn) {
  for (ControlContext *ctx = fn->control; ctx; ctx = ctx->prev)
    if (ctx->node->kind == ND_FOR || ctx->node->kind == ND_DO)
      return ctx->node;
  return NULL;
}

// Skip loops to find the nearest enclosing switch.
static Node *find_switch(FunctionContext *fn) {
  for (ControlContext *ctx = fn->control; ctx; ctx = ctx->prev)
    if (ctx->node->kind == ND_SWITCH)
      return ctx->node;
  return NULL;
}

// stmt = "return" expr? ";"
//      | "if" "(" expr ")" stmt ("else" stmt)?
//      | "switch" "(" expr ")" stmt
//      | "case" const-expr ("..." const-expr)? ":" stmt
//      | "default" ":" stmt
//      | "for" "(" expr-stmt expr? ";" expr? ")" stmt
//      | "while" "(" expr ")" stmt
//      | "do" stmt "while" "(" expr ")" ";"
//      | "asm" asm-stmt
//      | "goto" (ident | "*" expr) ";"
//      | "break" ";"
//      | "continue" ";"
//      | ident ":" stmt
//      | "{" compound-stmt
//      | expr-stmt
static Node *stmt(Parser *p) {
  Token *tok = peek(p);
  if (tok->kind == TK_RETURN) {
    Node *node = new_node(ND_RETURN, tok);
    advance(p);
    Type *ty = p->fn->obj->ty->func.ret;
    if (consume(p, TK_SEMICOLON)) {
      if (unwrap_atomic(ty)->kind != TY_VOID)
        error_tok(tok, "return with no value in non-void function");
      return node;
    }

    Node *exp = expr(p);
    expect(p, TK_SEMICOLON);
    exp = sema_value(exp);
    if (unwrap_atomic(ty)->kind == TY_VOID) {
      if (unwrap_atomic(exp->ty)->kind != TY_VOID)
        error_tok(tok, "return with a value in void function");
    } else {
      exp = sema_assign_convert(ty, exp);
    }
    node->lhs = exp;
    return node;
  }

  if (tok->kind == TK_IF) {
    Node *node = new_node(ND_IF, tok);
    advance(p);
    expect(p, TK_LPAREN);
    node->cond = expr(p);
    expect(p, TK_RPAREN);
    node->then = stmt(p);
    if (consume(p, TK_ELSE))
      node->_else = stmt(p);
    sema_stmt(node);
    return node;
  }

  if (tok->kind == TK_SWITCH) {
    Node *node = new_node(ND_SWITCH, tok);
    advance(p);
    expect(p, TK_LPAREN);
    node->cond = expr(p);
    expect(p, TK_RPAREN);

    node->break_label = new_unique_name(p);
    ControlContext ctx;
    enter_control(p, &ctx, node);
    node->then = stmt(p);
    leave_control(p, &ctx);
    sema_stmt(node);
    return node;
  }

  if (tok->kind == TK_CASE) {
    Node *sw = find_switch(p->fn);
    if (!sw)
      error_tok(tok, "stray case");

    Node *node = new_node(ND_CASE, tok);
    advance(p);
    int begin = const_expr(p);
    int end;

    if (consume(p, TK_ELLIPSIS)) {
      // [GNU] Case ranges, e.g. "case 1 ... 5:"
      end = const_expr(p);
      if (end < begin)
        error_tok(peek(p), "empty case range specified");
    } else {
      end = begin;
    }

    expect(p, TK_COLON);
    node->label = new_unique_name(p);
    node->lhs = stmt(p);
    node->begin = begin;
    node->end = end;
    node->case_next = sw->case_next;
    sw->case_next = node;
    return node;
  }

  if (tok->kind == TK_DEFAULT) {
    Node *sw = find_switch(p->fn);
    if (!sw)
      error_tok(tok, "stray default");

    Node *node = new_node(ND_CASE, tok);
    advance(p);
    expect(p, TK_COLON);
    node->label = new_unique_name(p);
    node->lhs = stmt(p);
    sw->default_case = node;
    return node;
  }

  if (tok->kind == TK_FOR) {
    Node *node = new_node(ND_FOR, tok);
    advance(p);
    expect(p, TK_LPAREN);

    enter_scope(p);

    node->break_label = new_unique_name(p);
    node->cont_label = new_unique_name(p);
    ControlContext ctx;
    enter_control(p, &ctx, node);

    if (is_typename(p, peek(p))) {
      Type *basety = declspec(p, NULL);
      node->init = declaration(p, basety, NULL, false);
    } else {
      node->init = expr_stmt(p);
    }

    if (!check(p, TK_SEMICOLON))
      node->cond = expr(p);
    expect(p, TK_SEMICOLON);

    if (!check(p, TK_RPAREN))
      node->inc = expr(p);
    expect(p, TK_RPAREN);

    node->then = stmt(p);

    leave_scope(p);
    leave_control(p, &ctx);
    sema_stmt(node);
    return node;
  }

  if (tok->kind == TK_WHILE) {
    Node *node = new_node(ND_FOR, tok);
    advance(p);
    expect(p, TK_LPAREN);
    node->cond = expr(p);
    expect(p, TK_RPAREN);

    node->break_label = new_unique_name(p);
    node->cont_label = new_unique_name(p);
    ControlContext ctx;
    enter_control(p, &ctx, node);

    node->then = stmt(p);

    leave_control(p, &ctx);
    sema_stmt(node);
    return node;
  }

  if (tok->kind == TK_DO) {
    Node *node = new_node(ND_DO, tok);

    node->break_label = new_unique_name(p);
    node->cont_label = new_unique_name(p);
    ControlContext ctx;
    enter_control(p, &ctx, node);

    advance(p);
    node->then = stmt(p);

    // Leave before parsing the trailing condition.
    leave_control(p, &ctx);

    expect(p, TK_WHILE);
    expect(p, TK_LPAREN);
    node->cond = expr(p);
    expect(p, TK_RPAREN);
    expect(p, TK_SEMICOLON);
    sema_stmt(node);
    return node;
  }

  if (tok->kind == TK_ASM)
    return asm_stmt(p);

  if (tok->kind == TK_GOTO) {
    advance(p);
    if (check(p, TK_STAR)) {
      // [GNU] `goto *ptr` jumps to the address specified by `ptr`.
      Node *node = new_node(ND_GOTO_EXPR, tok);
      advance(p);
      node->lhs = expr(p);
      expect(p, TK_SEMICOLON);
      sema_stmt(node);
      return node;
    }

    Node *node = new_node(ND_GOTO, tok);
    node->label = get_ident(peek(p));
    advance(p);
    node->goto_next = p->fn->gotos;
    p->fn->gotos = node;
    expect(p, TK_SEMICOLON);
    return node;
  }

  if (tok->kind == TK_BREAK) {
    Node *target = find_break_target(p->fn);
    if (!target)
      error_tok(tok, "stray break");
    Node *node = new_node(ND_GOTO, tok);
    node->unique_label = target->break_label;
    advance(p);
    expect(p, TK_SEMICOLON);
    return node;
  }

  if (tok->kind == TK_CONTINUE) {
    Node *target = find_continue_target(p->fn);
    if (!target)
      error_tok(tok, "stray continue");
    Node *node = new_node(ND_GOTO, tok);
    node->unique_label = target->cont_label;
    advance(p);
    expect(p, TK_SEMICOLON);
    return node;
  }

  if (tok->kind == TK_IDENT && lookahead(p, 1)->kind == TK_COLON) {
    Node *node = new_node(ND_LABEL, tok);
    node->label = strndup(tok->loc, tok->len);
    node->unique_label = new_unique_name(p);
    advance(p);
    advance(p);
    node->lhs = stmt(p);
    node->goto_next = p->fn->labels;
    p->fn->labels = node;
    return node;
  }

  if (tok->kind == TK_LBRACE) {
    advance(p);
    return compound_stmt(p);
  }

  return expr_stmt(p);
}

// compound-stmt = (typedef | declaration | stmt)* "}"
static Node *compound_stmt(Parser *p) {
  Node *node = new_node(ND_BLOCK, peek(p));
  Node head = {};
  Node *cur = &head;

  enter_scope(p);

  while (!check(p, TK_RBRACE)) {
    if (is_typename(p, peek(p)) && lookahead(p, 1)->kind != TK_COLON) {
      VarAttr attr = {};
      Type *basety = declspec(p, &attr);

      if (attr.is_typedef) {
        parse_typedef(p, basety);
        continue;
      }

      cur = cur->next = declaration(p, basety, &attr, false);
    } else {
      cur = cur->next = stmt(p);
    }
  }

  leave_scope(p);

  node->body = head.next;
  expect(p, TK_RBRACE);
  return node;
}

// expr-stmt = expr? ";"
static Node *expr_stmt(Parser *p) {
  if (check(p, TK_SEMICOLON)) {
    Token *tok = advance(p);
    Node *node = new_node(ND_BLOCK, tok);
    return node;
  }

  Token *tok = peek(p);
  Node *node = new_expr_stmt(expr(p), tok);
  expect(p, TK_SEMICOLON);
  return node;
}

// expr = parse_expr(BP_COMMA)
static Node *expr(Parser *p) { return parse_expr(p, BP_COMMA); }

int64_t eval(Node *node) { return eval2(node, NULL); }

// Evaluate a given node as a constant expression.
//
// A constant expression is either just a number or ptr+n where ptr
// is a pointer to a global variable and n is a positive/negative
// number. The latter form is accepted only as an initialization
// expression for a global variable.
int64_t eval2(Node *node, Node **label_node) {
  if (is_flonum(node->ty))
    return eval_double(node);

  switch (node->kind) {
  case ND_ADD: {
    Type *base = type_base(node->lhs->ty);
    if (base) {
      // node->rhs is the element index; convert to byte offset.
      return eval2(node->lhs, label_node) + eval(node->rhs) * type_size(base);
    }
    return eval2(node->lhs, label_node) + eval(node->rhs);
  }
  case ND_SUB: {
    Type *base = type_base(node->lhs->ty);
    if (base) {
      // Pointer subtraction yields an element count, not a byte offset.
      if (type_base(node->rhs->ty)) {
        Node *lhs_label = NULL;
        Node *rhs_label = NULL;
        int64_t lhs = eval2(node->lhs, label_node ? &lhs_label : NULL);
        int64_t rhs = eval2(node->rhs, label_node ? &rhs_label : NULL);
        int size = type_size(base);
        if (size <= 0)
          error_tok(node->tok, "not a compile-time constant");
        if (label_node) {
          if (lhs_label || rhs_label) {
            if (!lhs_label || !rhs_label || lhs_label->kind != ND_VAR ||
                rhs_label->kind != ND_VAR || lhs_label->var != rhs_label->var)
              error_tok(node->tok, "not a compile-time constant");
          }
          *label_node = NULL;
        }
        return (lhs - rhs) / size;
      }
      return eval2(node->lhs, label_node) - eval(node->rhs) * type_size(base);
    }
    return eval2(node->lhs, label_node) - eval(node->rhs);
  }
  case ND_MUL:
    return eval(node->lhs) * eval(node->rhs);
  case ND_DIV:
    if (is_unsigned(node->ty))
      return (uint64_t)eval(node->lhs) / eval(node->rhs);
    return eval(node->lhs) / eval(node->rhs);
  case ND_NEG:
    return -eval(node->lhs);
  case ND_MOD:
    if (is_unsigned(node->ty))
      return (uint64_t)eval(node->lhs) % eval(node->rhs);
    return eval(node->lhs) % eval(node->rhs);
  case ND_BITAND:
    return eval(node->lhs) & eval(node->rhs);
  case ND_BITOR:
    return eval(node->lhs) | eval(node->rhs);
  case ND_BITXOR:
    return eval(node->lhs) ^ eval(node->rhs);
  case ND_SHL:
    return eval(node->lhs) << eval(node->rhs);
  case ND_SHR:
    if (is_unsigned(node->ty) && type_size(node->ty) == 8)
      return (uint64_t)eval(node->lhs) >> eval(node->rhs);
    return eval(node->lhs) >> eval(node->rhs);
  case ND_EQ:
    return eval(node->lhs) == eval(node->rhs);
  case ND_NE:
    return eval(node->lhs) != eval(node->rhs);
  case ND_LT:
    if (is_pointer_type(node->lhs->ty) || is_unsigned(node->lhs->ty))
      return (uint64_t)eval(node->lhs) < (uint64_t)eval(node->rhs);
    return eval(node->lhs) < eval(node->rhs);
  case ND_LE:
    if (is_pointer_type(node->lhs->ty) || is_unsigned(node->lhs->ty))
      return (uint64_t)eval(node->lhs) <= (uint64_t)eval(node->rhs);
    return eval(node->lhs) <= eval(node->rhs);
  case ND_COND:
    return eval(node->cond) ? eval2(node->then, label_node)
                            : eval2(node->_else, label_node);
  case ND_COMMA:
    return eval2(node->rhs, label_node);
  case ND_NOT:
    return !eval(node->lhs);
  case ND_BITNOT:
    return ~eval(node->lhs);
  case ND_LOGAND:
    return eval(node->lhs) && eval(node->rhs);
  case ND_LOGOR:
    return eval(node->lhs) || eval(node->rhs);
  case ND_CAST: {
    if (node->cast_kind == CAST_ARRAY_TO_POINTER ||
        node->cast_kind == CAST_FUNCTION_TO_POINTER)
      return eval_lval_addr_offset(node->lhs, label_node);
    if (node->cast_kind == CAST_LVALUE_TO_RVALUE)
      error_tok(node->tok, "not a compile-time constant");
    if (is_flonum(node->lhs->ty) && is_integer(node->ty)) {
      uint64_t out;
      if (!convert_float_constant(eval_double(node->lhs), node->ty, &out))
        error_tok(node->tok, "not a compile-time constant");
      return out;
    }
    // Converting a pointer constant to _Bool tests non-nullness instead of
    // keeping a relocation that may have a zero byte offset.
    if (unwrap_atomic(node->ty)->kind == TY_BOOL &&
        is_pointer_type(node->lhs->ty)) {
      Node *label = NULL;
      int64_t val = eval2(node->lhs, &label);
      if (label_node)
        *label_node = NULL;
      return label || val != 0;
    }
    int64_t val = eval2(node->lhs, label_node);
    if (is_integer(node->ty))
      return convert_int_constant(node->ty, (uint64_t)val);
    return val;
  }
  case ND_ADDR:
    return eval_lval_addr_offset(node->lhs, label_node);
  case ND_LABEL_VAL:
    // in fact any ND_LABEL_VAL must be in a function definition
    // so node->parent_fn->is_live is always true
    assert(node->parent_fn->is_live);
    if (label_node)
      *label_node = node;
    return 0;
  case ND_MEMBER:
    if (!label_node)
      error_tok(node->tok, "not a compile-time constant");
    if (node->ty->kind != TY_ARRAY)
      error_tok(node->tok, "invalid initializer");
    return eval_lval_addr_offset(node->lhs, label_node) + node->member->offset;
  case ND_VAR:
    if (!label_node)
      error_tok(node->tok, "not a compile-time constant");
    if (node->var->ty->kind != TY_ARRAY && node->var->ty->kind != TY_FUNC)
      error_tok(node->tok, "invalid initializer");
    node->var->is_live = true;
    *label_node = node;
    return 0;
  case ND_NUM:
    return node->val;
  default:
    break;
  }

  error_tok(node->tok, "not a compile-time constant");
}

static int64_t eval_lval_addr_offset(Node *node, Node **label_node) {
  switch (node->kind) {
  case ND_VAR:
    if (node->var->kind == OBJ_LOCAL)
      error_tok(node->tok, "not a compile-time constant");
    if (!label_node)
      error_tok(node->tok, "not a compile-time constant");
    node->var->is_live = true;
    *label_node = node;
    return 0;
  case ND_DEREF:
    return eval2(node->lhs, label_node);
  case ND_MEMBER:
    return eval_lval_addr_offset(node->lhs, label_node) + node->member->offset;
  case ND_ADD: {
    Type *base = type_base(node->lhs->ty);
    if (base) {
      // ptr
      return eval_lval_addr_offset(node->lhs, label_node) +
             eval(node->rhs) * type_size(base);
    }
    break;
  }
  case ND_SUB: {
    Type *base = type_base(node->lhs->ty);
    if (base) {
      // ptr
      return eval_lval_addr_offset(node->lhs, label_node) -
             eval(node->rhs) * type_size(base);
    }
    break;
  }
  default:
    break;
  }

  error_tok(node->tok, "invalid initializer");
}

// Normalize an integer value to the given integer type without host UB.
static uint64_t convert_int_constant(Type *ty, uint64_t val) {
  ty = unwrap_atomic(ty);
  if (ty->kind == TY_BOOL)
    return val != 0;
  switch (type_size(ty)) {
  case 1:
    return is_unsigned(ty) ? (uint8_t)val : (uint64_t)(int64_t)(int8_t)val;
  case 2:
    return is_unsigned(ty) ? (uint16_t)val : (uint64_t)(int64_t)(int16_t)val;
  case 4:
    return is_unsigned(ty) ? (uint32_t)val : (uint64_t)(int64_t)(int32_t)val;
  default:
    return val;
  }
}

static bool convert_float_constant(long double val, Type *ty, uint64_t *out) {
  ty = unwrap_atomic(ty);
  if (ty->kind == TY_BOOL) {
    *out = val != 0;
    return true;
  }
  if (val != val)
    return false;
  if (val >= 9223372036854775808.0L || val < -9223372036854775808.0L)
    return false;
  *out = convert_int_constant(ty, (uint64_t)(int64_t)val);
  return true;
}

// Evaluate an integer constant expression without invoking UB on invalid
// subexpressions. When out is NULL, only operand kinds are checked.
static bool eval_const_int(Node *node, uint64_t *out) {
  if (!node || !node->ty || !is_integer(node->ty))
    return false;

  if (node->kind == ND_NUM) {
    if (out)
      *out = convert_int_constant(node->ty, node->val);
    return true;
  }

  if (node->kind == ND_CAST) {
    if (!node->lhs)
      return false;
    // Allow a floating literal as the immediate operand of an integer cast.
    if (node->lhs->kind == ND_NUM && node->lhs->ty && is_flonum(node->lhs->ty))
      return !out || convert_float_constant(node->lhs->fval, node->ty, out);
    uint64_t val;
    if (!eval_const_int(node->lhs, out ? &val : NULL))
      return false;
    if (out)
      *out = convert_int_constant(node->ty, val);
    return true;
  }

  if (node->kind == ND_COND) {
    if (!out)
      return eval_const_int(node->cond, NULL) &&
             eval_const_int(node->then, NULL) &&
             eval_const_int(node->_else, NULL);
    uint64_t cond, val;
    if (!eval_const_int(node->cond, &cond))
      return false;
    Node *chosen = cond ? node->then : node->_else;
    Node *other = cond ? node->_else : node->then;
    if (!eval_const_int(other, NULL) || !eval_const_int(chosen, &val))
      return false;
    *out = convert_int_constant(node->ty, val);
    return true;
  }

  if (node->kind == ND_LOGAND || node->kind == ND_LOGOR) {
    if (!out)
      return eval_const_int(node->lhs, NULL) && eval_const_int(node->rhs, NULL);
    uint64_t lhs, rhs;
    if (!eval_const_int(node->lhs, &lhs))
      return false;
    bool short_circuit = node->kind == ND_LOGAND ? lhs == 0 : lhs != 0;
    bool result = node->kind == ND_LOGOR;
    if (short_circuit) {
      if (!eval_const_int(node->rhs, NULL))
        return false;
    } else if (!eval_const_int(node->rhs, &rhs)) {
      return false;
    } else {
      result = rhs != 0;
    }
    *out = convert_int_constant(node->ty, result);
    return true;
  }

  if (node->kind == ND_NEG || node->kind == ND_BITNOT || node->kind == ND_NOT) {
    uint64_t val;
    if (!eval_const_int(node->lhs, out ? &val : NULL))
      return false;
    if (!out)
      return true;
    if (node->kind == ND_NEG)
      val = 0 - val;
    else if (node->kind == ND_BITNOT)
      val = ~val;
    else
      val = val == 0;
    *out = convert_int_constant(node->ty, val);
    return true;
  }

  switch (node->kind) {
  case ND_ADD:
  case ND_SUB:
  case ND_MUL:
  case ND_DIV:
  case ND_MOD:
  case ND_BITAND:
  case ND_BITOR:
  case ND_BITXOR:
  case ND_SHL:
  case ND_SHR:
  case ND_EQ:
  case ND_NE:
  case ND_LT:
  case ND_LE:
    break;
  default:
    return false;
  }

  uint64_t lhs, rhs;
  if (!eval_const_int(node->lhs, out ? &lhs : NULL) ||
      !eval_const_int(node->rhs, out ? &rhs : NULL))
    return false;
  if (!out)
    return true;

  uint64_t val;
  switch (node->kind) {
  case ND_ADD:
    val = lhs + rhs;
    break;
  case ND_SUB:
    val = lhs - rhs;
    break;
  case ND_MUL:
    val = lhs * rhs;
    break;
  case ND_BITAND:
    val = lhs & rhs;
    break;
  case ND_BITOR:
    val = lhs | rhs;
    break;
  case ND_BITXOR:
    val = lhs ^ rhs;
    break;
  case ND_DIV:
  case ND_MOD:
    if (rhs == 0)
      return false;
    if (is_unsigned(node->ty)) {
      val = node->kind == ND_DIV ? lhs / rhs : lhs % rhs;
    } else {
      int64_t a = (int64_t)lhs, b = (int64_t)rhs;
      if (a == INT64_MIN && b == -1) {
        if (node->kind == ND_DIV)
          return false;
        val = 0;
      } else {
        val = node->kind == ND_DIV ? (uint64_t)(a / b) : (uint64_t)(a % b);
      }
    }
    break;
  case ND_SHL:
  case ND_SHR: {
    int width = type_size(node->ty) * 8;
    if (width <= 0 || rhs >= (uint64_t)width)
      return false;
    if (node->kind == ND_SHL) {
      val = lhs << (unsigned)rhs;
    } else if (is_unsigned(node->ty) || (int64_t)lhs >= 0 || rhs == 0) {
      val = lhs >> (unsigned)rhs;
    } else {
      val = (lhs >> (unsigned)rhs) | (~(uint64_t)0 << (64 - (unsigned)rhs));
    }
    break;
  }
  case ND_EQ:
  case ND_NE:
    val = node->kind == ND_EQ ? lhs == rhs : lhs != rhs;
    break;
  case ND_LT:
  case ND_LE:
    if (is_unsigned(node->lhs->ty))
      val = node->kind == ND_LT ? lhs < rhs : lhs <= rhs;
    else {
      int64_t a = (int64_t)lhs, b = (int64_t)rhs;
      val = node->kind == ND_LT ? a < b : a <= b;
    }
    break;
  }
  *out = convert_int_constant(node->ty, val);
  return true;
}

static bool is_unqualified_void_pointer(Type *ty) {
  ty = unwrap_atomic(ty);
  if (!ty || ty->kind != TY_PTR || ty->quals)
    return false;
  Type *base = unwrap_atomic(ty->ptr.base);
  return base && base->kind == TY_VOID && base->quals == 0;
}

bool is_null_pointer_constant(Node *node) {
  if (!node)
    return false;

  uint64_t val;
  if (node->kind == ND_CAST && is_unqualified_void_pointer(node->ty))
    return node->lhs && eval_const_int(node->lhs, &val) && val == 0;

  if (!node->ty || !is_integer(node->ty))
    return false;
  return eval_const_int(node, &val) && val == 0;
}

static bool is_const_expr(Node *node) {
  switch (node->kind) {
  case ND_ADD:
  case ND_SUB:
  case ND_MUL:
  case ND_DIV:
  case ND_BITAND:
  case ND_BITOR:
  case ND_BITXOR:
  case ND_SHL:
  case ND_SHR:
  case ND_EQ:
  case ND_NE:
  case ND_LT:
  case ND_LE:
  case ND_LOGAND:
  case ND_LOGOR:
    return is_const_expr(node->lhs) && is_const_expr(node->rhs);
  case ND_COND:
    if (!is_const_expr(node->cond))
      return false;
    return is_const_expr(eval(node->cond) ? node->then : node->_else);
  case ND_COMMA:
    return is_const_expr(node->rhs);
  case ND_NEG:
  case ND_NOT:
  case ND_BITNOT:
  case ND_CAST:
    return is_const_expr(node->lhs);
  case ND_NUM:
    return true;
  default:
    break;
  }

  return false;
}

static int64_t const_expr(Parser *p) {
  Node *node = conditional(p);
  return eval(node);
}

double eval_double(Node *node) {
  if (is_integer(node->ty)) {
    if (is_unsigned(node->ty))
      return (unsigned long)eval(node);
    return eval(node);
  }

  switch (node->kind) {
  case ND_ADD:
    return eval_double(node->lhs) + eval_double(node->rhs);
  case ND_SUB:
    return eval_double(node->lhs) - eval_double(node->rhs);
  case ND_MUL:
    return eval_double(node->lhs) * eval_double(node->rhs);
  case ND_DIV:
    return eval_double(node->lhs) / eval_double(node->rhs);
  case ND_NEG:
    return -eval_double(node->lhs);
  case ND_COND:
    return eval_double(node->cond) ? eval_double(node->then)
                                   : eval_double(node->_else);
  case ND_COMMA:
    return eval_double(node->rhs);
  case ND_CAST:
    if (is_flonum(node->lhs->ty))
      return eval_double(node->lhs);
    return eval(node->lhs);
  case ND_NUM:
    return node->fval;
  default:
    break;
  }

  error_tok(node->tok, "not a compile-time constant");
}

// assign = parse_expr(BP_ASSIGN)
static Node *assign(Parser *p) { return parse_expr(p, BP_ASSIGN); }

// conditional = parse_expr(BP_CONDITIONAL)
static Node *conditional(Parser *p) { return parse_expr(p, BP_CONDITIONAL); }

// Parse `? expr : conditional` after `?` has been consumed.
static Node *parse_conditional_rhs(Parser *p, Node *cond, Token *tok,
                                   int min_bp) {
  if (consume(p, TK_COLON)) {
    // [GNU] Compile `a ?: b` as `tmp = a, (tmp ? tmp : b)`.
    cond = sema_value(cond);
    Obj *var = new_lvar(p, "", cond->ty);
    Node *lhs = new_binary(ND_ASSIGN, new_var_node(var, tok), cond, tok);
    Node *rhs = new_node(ND_COND, tok);
    rhs->cond = new_var_node(var, tok);
    rhs->then = new_var_node(var, tok);
    rhs->_else = parse_expr(p, min_bp);
    sema_expr(rhs);
    // Use ND_COMMA to preserve constant evaluation support.
    return new_binary(ND_COMMA, lhs, rhs, tok);
  }

  Node *node = new_node(ND_COND, tok);
  node->cond = cond;
  node->then = expr(p);
  expect(p, TK_COLON);
  node->_else = parse_expr(p, min_bp);
  sema_expr(node);
  return node;
}

// Left-associative operators use bp+1 on the right; right-associative
// assignment and conditional reuse bp on the right. Postfix operators
// share the same table and are parsed one step at a time in the loop.
static const uint8_t precedence[TK_COUNT] = {
    [TK_COMMA] = BP_COMMA,
    [TK_ASSIGN] = BP_ASSIGN,
    [TK_PLUS_ASSIGN] = BP_ASSIGN,
    [TK_MINUS_ASSIGN] = BP_ASSIGN,
    [TK_MUL_ASSIGN] = BP_ASSIGN,
    [TK_SLASH_ASSIGN] = BP_ASSIGN,
    [TK_PERCENT_ASSIGN] = BP_ASSIGN,
    [TK_AMP_ASSIGN] = BP_ASSIGN,
    [TK_PIPE_ASSIGN] = BP_ASSIGN,
    [TK_CARET_ASSIGN] = BP_ASSIGN,
    [TK_SHL_ASSIGN] = BP_ASSIGN,
    [TK_SHR_ASSIGN] = BP_ASSIGN,
    [TK_QUESTION] = BP_CONDITIONAL,
    [TK_LOGOR] = BP_LOGOR,
    [TK_LOGAND] = BP_LOGAND,
    [TK_PIPE] = BP_BITOR,
    [TK_CARET] = BP_BITXOR,
    [TK_AMP] = BP_BITAND,
    [TK_EQ] = BP_EQUALITY,
    [TK_NE] = BP_EQUALITY,
    [TK_LT] = BP_RELATIONAL,
    [TK_LE] = BP_RELATIONAL,
    [TK_GT] = BP_RELATIONAL,
    [TK_GE] = BP_RELATIONAL,
    [TK_SHL] = BP_SHIFT,
    [TK_SHR] = BP_SHIFT,
    [TK_PLUS] = BP_ADD,
    [TK_MINUS] = BP_ADD,
    [TK_STAR] = BP_MUL,
    [TK_SLASH] = BP_MUL,
    [TK_PERCENT] = BP_MUL,
    [TK_LPAREN] = BP_POSTFIX,
    [TK_LBRACKET] = BP_POSTFIX,
    [TK_DOT] = BP_POSTFIX,
    [TK_ARROW] = BP_POSTFIX,
    [TK_INC] = BP_POSTFIX,
    [TK_DEC] = BP_POSTFIX,
};

static Node *parse_tail(Parser *p, Node *lhs, int min_bp) {
  for (;;) {
    Token *tok = peek(p);
    int bp = precedence[tok->kind];
    if (bp < min_bp)
      return lhs;

    advance(p);
    if (bp == BP_POSTFIX) {
      lhs = parse_postfix(p, lhs, tok);
      continue;
    }

    int rhs_bp = (bp == BP_ASSIGN || bp == BP_CONDITIONAL) ? bp : bp + 1;
    lhs = parse_infix(p, lhs, tok, rhs_bp);
  }
}

static Node *parse_expr(Parser *p, int min_bp) {
  return parse_tail(p, parse_prefix(p, true), min_bp);
}

// A unary-expression cannot start with a cast. sizeof, _Alignof, ++ and --
// take unary-expression operands, while casts and other unary operators
// take cast-expression operands.
static Node *parse_unary(Parser *p) {
  return parse_tail(p, parse_prefix(p, false), BP_PREFIX);
}

static Node *parse_infix(Parser *p, Node *lhs, Token *tok, int min_bp) {
  if (tok->kind == TK_QUESTION)
    return parse_conditional_rhs(p, lhs, tok, min_bp);

  Node *rhs = parse_expr(p, min_bp);

  switch (tok->kind) {
  case TK_COMMA:
    return new_binary(ND_COMMA, lhs, rhs, tok);
  case TK_ASSIGN:
    return new_binary(ND_ASSIGN, lhs, rhs, tok);
  case TK_PLUS_ASSIGN:
    return new_binary(ND_SA_ADD, lhs, rhs, tok);
  case TK_MINUS_ASSIGN:
    return new_binary(ND_SA_SUB, lhs, rhs, tok);
  case TK_MUL_ASSIGN:
    return new_binary(ND_SA_MUL, lhs, rhs, tok);
  case TK_SLASH_ASSIGN:
    return new_binary(ND_SA_DIV, lhs, rhs, tok);
  case TK_PERCENT_ASSIGN:
    return new_binary(ND_SA_MOD, lhs, rhs, tok);
  case TK_AMP_ASSIGN:
    return new_binary(ND_SA_BITAND, lhs, rhs, tok);
  case TK_PIPE_ASSIGN:
    return new_binary(ND_SA_BITOR, lhs, rhs, tok);
  case TK_CARET_ASSIGN:
    return new_binary(ND_SA_BITXOR, lhs, rhs, tok);
  case TK_SHL_ASSIGN:
    return new_binary(ND_SA_SHL, lhs, rhs, tok);
  case TK_SHR_ASSIGN:
    return new_binary(ND_SA_SHR, lhs, rhs, tok);
  case TK_PLUS:
    return new_binary(ND_ADD, lhs, rhs, tok);
  case TK_MINUS:
    return new_binary(ND_SUB, lhs, rhs, tok);
  case TK_STAR:
    return new_binary(ND_MUL, lhs, rhs, tok);
  case TK_SLASH:
    return new_binary(ND_DIV, lhs, rhs, tok);
  case TK_PERCENT:
    return new_binary(ND_MOD, lhs, rhs, tok);
  case TK_SHL:
    return new_binary(ND_SHL, lhs, rhs, tok);
  case TK_SHR:
    return new_binary(ND_SHR, lhs, rhs, tok);
  case TK_LT:
    return new_binary(ND_LT, lhs, rhs, tok);
  case TK_LE:
    return new_binary(ND_LE, lhs, rhs, tok);
  case TK_GT:
    return new_binary(ND_LT, rhs, lhs, tok);
  case TK_GE:
    return new_binary(ND_LE, rhs, lhs, tok);
  case TK_EQ:
    return new_binary(ND_EQ, lhs, rhs, tok);
  case TK_NE:
    return new_binary(ND_NE, lhs, rhs, tok);
  case TK_AMP:
    return new_binary(ND_BITAND, lhs, rhs, tok);
  case TK_CARET:
    return new_binary(ND_BITXOR, lhs, rhs, tok);
  case TK_PIPE:
    return new_binary(ND_BITOR, lhs, rhs, tok);
  case TK_LOGAND:
    return new_binary(ND_LOGAND, lhs, rhs, tok);
  case TK_LOGOR:
    return new_binary(ND_LOGOR, lhs, rhs, tok);
  default:
    error_tok(tok, "invalid expression");
  }
}

// The type-name has already been parsed and the cursor is at "{".
static Node *parse_compound_literal(Parser *p, Type *ty, Token *start) {
  Token *init_tok = peek(p);
  if (p->scope->next == NULL) {
    // global scope
    Obj *var = new_anon_gvar(p, ty);
    // global compound literal reference this anonymous var
    var->is_live = true;
    gvar_initializer(p, var);
    return new_var_node(var, start);
  }

  Obj *var = new_lvar(p, "", ty);
  Node *lhs = lvar_initializer(p, var);
  Node *rhs = new_var_node(var, init_tok);
  // Keep the original type so outer contexts such as sizeof/_Alignof
  // can decide whether to decay it. Keep using comma, not seq format.
  Node *node = new_node(ND_COMMA, start);
  node->lhs = lhs;
  node->rhs = rhs;
  sema_comma_preserve(node);
  return node;
}

static Node *size_or_align_of_node(Node *node, bool is_sizeof, Token *tok) {
  if (is_sizeof) {
    if (node->ty->kind == TY_VLA)
      return new_var_node(node->ty->vla.size, tok);
    return new_ulong(type_size(node->ty), tok);
  }
  return new_ulong(type_align(node->ty), tok);
}

// parse-prefix = "(" type-name ")" ("{" initializer-list "}" | parse-expr)
//              | ("+" | "-" | "*" | "&" | "!" | "~") cast
//              | ("++" | "--") unary
//              | "&&" ident
//              | primary
//
// `allow_cast` is false when parsing a unary-expression operand.
static Node *parse_prefix(Parser *p, bool allow_cast) {
  Token *tok = peek(p);
  if (check(p, TK_LPAREN) && is_typename(p, lookahead(p, 1))) {
    Token *start = advance(p);
    Type *ty = typename(p);
    expect(p, TK_RPAREN);

    // Parse a compound literal here so the type is parsed only once and
    // postfix operators bind to it in the Pratt loop.
    if (check(p, TK_LBRACE))
      return parse_compound_literal(p, ty, start);

    if (!allow_cast)
      error_tok(start, "expected expression");

    // type cast
    Node *node = new_explicit_cast(parse_expr(p, BP_PREFIX), ty);
    node->tok = start;
    Type *base = type_base(ty);
    if (is_pointer_type(ty) && base && base->kind == TY_VLA &&
        !base->vla.size) {
      Node *seq = new_seq(start);
      compute_vla_size(p, seq, ty, start);
      seq_add_node(seq, node);
      sema_expr(seq);
      return seq;
    }
    return node;
  }

  if (tok->kind == TK_PLUS) {
    advance(p);
    return sema_unary_plus(parse_expr(p, BP_PREFIX));
  }

  if (tok->kind == TK_MINUS) {
    advance(p);
    return new_unary(ND_NEG, parse_expr(p, BP_PREFIX), tok);
  }

  if (tok->kind == TK_AMP) {
    advance(p);
    Node *lhs = parse_expr(p, BP_PREFIX);
    // NO TYPE DECAY
    if (lhs->kind == ND_MEMBER && lhs->member->is_bitfield)
      error_tok(tok, "cannot take address of bitfield");
    return new_unary(ND_ADDR, lhs, tok);
  }

  if (tok->kind == TK_STAR) {
    advance(p);
    Node *node = parse_expr(p, BP_PREFIX);
    return new_unary(ND_DEREF, node, tok);
  }

  if (tok->kind == TK_BANG) {
    advance(p);
    return new_unary(ND_NOT, parse_expr(p, BP_PREFIX), tok);
  }

  if (tok->kind == TK_TILDE) {
    advance(p);
    return new_unary(ND_BITNOT, parse_expr(p, BP_PREFIX), tok);
  }

  // Read ++i as i+=1
  if (tok->kind == TK_INC) {
    advance(p);
    return new_binary(ND_SA_ADD, parse_unary(p), new_num(1, tok), tok);
  }

  // Read --i as i-=1
  if (tok->kind == TK_DEC) {
    advance(p);
    return new_binary(ND_SA_SUB, parse_unary(p), new_num(1, tok), tok);
  }

  // [GNU] labels-as-values
  if (tok->kind == TK_LOGAND) {
    if (!p->fn)
      error_tok(tok, "label address used outside of a function");
    Node *node = new_node(ND_LABEL_VAL, tok);
    advance(p);
    node->label = get_ident(peek(p));
    advance(p);
    node->goto_next = p->fn->gotos;
    node->parent_fn = p->fn->obj;
    p->fn->gotos = node;
    sema_expr(node);
    return node;
  }

  return primary(p);
}

static void check_complete_member(Token *tok, Type *ty) {
  while (ty->kind == TY_ARRAY)
    ty = ty->array.elem;
  if (is_agg_type(ty) && ty->record->state != RECORD_COMPLETE)
    error_tok(tok, "field has incomplete type");
}

// struct-members = (declspec declarator (","  declarator)* ";")*
static void struct_members(Parser *p, Type *ty) {
  Member head = {};
  Member *cur = &head;
  int idx = 0;

  while (!check(p, TK_RBRACE)) {
    Token *start = peek(p);
    VarAttr attr = {};
    Type *basety = declspec(p, &attr);
    bool first = true;

    // Anonymous struct member
    if (is_agg_type(basety) && consume(p, TK_SEMICOLON)) {
      check_complete_member(start, basety);
      Member *mem = calloc(1, sizeof(Member));
      mem->ty = basety;
      mem->idx = idx++;
      mem->align = attr.align ? attr.align : type_align(mem->ty);
      cur = cur->next = mem;
      continue;
    }

    // Regular struct members
    while (!consume(p, TK_SEMICOLON)) {
      if (!first)
        expect(p, TK_COMMA);
      first = false;

      Member *mem = calloc(1, sizeof(Member));
      Declarator decl = declarator(p, basety);
      mem->ty = decl.ty;
      check_complete_member(decl.name ? decl.name : start, mem->ty);
      if (check(p, TK___ATTRIBUTE__)) {
        attribute_list(p, ty, true);
      }
      mem->name = decl.name;
      mem->idx = idx++;
      mem->align = attr.align ? attr.align : type_align(mem->ty);

      if (consume(p, TK_COLON)) {
        mem->is_bitfield = true;
        mem->bit_width = const_expr(p);
      }

      cur = cur->next = mem;
    }
  }

  // If the last element is an array of incomplete type, it's
  // called a "flexible array member". It should behave as if
  // if were a zero-sized array.
  if (cur != &head && cur->ty->kind == TY_ARRAY && cur->ty->array.len < 0) {
    cur->ty = array_of(cur->ty->array.elem, 0);
    ty->record->is_flexible = true;
  }

  expect(p, TK_RBRACE);
  ty->record->members = head.next;
}

// attribute = ("__attribute__" "(" "(" "packed" ")" ")")*
static void attribute_list(Parser *p, Type *ty, bool record_definition) {
  while (consume(p, TK___ATTRIBUTE__)) {
    expect(p, TK_LPAREN);
    expect(p, TK_LPAREN);

    bool first = true;

    while (!consume(p, TK_RPAREN)) {
      if (!first)
        expect(p, TK_COMMA);
      first = false;

      if (consume_text(p, "packed") || consume_text(p, "__packed__")) {
        if (record_definition && is_agg_type(ty))
          ty->record->is_packed = true;
        continue;
      }

      if (consume_text(p, "aligned") || consume_text(p, "__aligned__")) {
        if (consume(p, TK_LPAREN)) {
          int align = const_expr(p);
          expect(p, TK_RPAREN);
          if (record_definition)
            type_set_align(ty, align);
          else
            ty->align_override = align;
        }
        continue;
      }

      if (consume_text(p, "__pure__")) {
        continue;
      }

      if (consume_text(p, "__nothrow__")) {
        continue;
      }

      if (consume_text(p, "__malloc__")) {
        continue;
      }

      if (consume_text(p, "__warn_unused_result__")) {
        continue;
      }

      if (consume_text(p, "__noreturn__")) {
        continue;
      }

      if (consume_text(p, "__const__")) {
        continue;
      }
      if (consume_text(p, "__leaf__")) {
        continue;
      }

      if (consume_text(p, "__weak__")) {
        continue;
      }

      if (consume_text(p, "noinline")) {
        continue;
      }

      if (consume_text(p, "noreturn")) {
        continue;
      }

      if (consume_text(p, "deprecated") || consume_text(p, "__deprecated__")) {
        continue;
      }

      if (consume_text(p, "__format__") || consume_text(p, "format")) {
        expect(p, TK_LPAREN);
        advance(p); // __printf__ or something
        expect(p, TK_COMMA);
        const_expr(p);
        expect(p, TK_COMMA);
        const_expr(p);
        expect(p, TK_RPAREN);
        continue;
      }

      if (consume_text(p, "visibility")) {
        expect(p, TK_LPAREN);
        advance(p);
        expect(p, TK_RPAREN);
        continue;
      }

      if (consume_text(p, "__nonnull__")) {
        expect(p, TK_LPAREN);
        const_expr(p);
        while (consume(p, TK_COMMA)) {
          const_expr(p);
        }
        expect(p, TK_RPAREN);
        continue;
      }

      if (consume_text(p, "__mode__")) {
        expect(p, TK_LPAREN);
        advance(p);
        expect(p, TK_RPAREN);
        continue;
      }

      error_tok(peek(p), "unknown attribute");
    }

    expect(p, TK_RPAREN);
  }
}

static char *tag_kind_name(TypeKind kind) {
  switch (kind) {
  case TY_STRUCT:
    return "struct";
  case TY_UNION:
    return "union";
  case TY_ENUM:
    return "enum";
  default:
    return "tag";
  }
}

static void check_tag_kind(Token *tag, Type *ty, TypeKind kind) {
  if (ty->kind == kind)
    return;
  if (kind == TY_ENUM)
    error_tok(tag, "not an enum tag");
  error_tok(tag, "not a %s tag", tag_kind_name(kind));
}

static void error_tag_redefinition(Token *tag, TypeKind kind) {
  error_tok(tag, "redefinition of %s %.*s", tag_kind_name(kind), tag->len,
            tag->loc);
}

static Type *new_agg_type(TypeKind kind) {
  Type *ty = struct_type();
  ty->kind = kind;
  return ty;
}

// struct-union-decl = attribute? ident? ("{" struct-members)?
static Type *struct_union_decl(Parser *p, TypeKind kind, bool *defined) {
  *defined = false;

  // Leading attributes need a type to attach to; this is the only case where
  // a new type may be allocated before resolving an existing tag.
  Type *ty = NULL;
  int default_align = 0;
  if (check(p, TK___ATTRIBUTE__)) {
    ty = new_agg_type(kind);
    default_align = type_align(ty);
    attribute_list(p, ty, true);
  }

  // Read a tag.
  Token *tag = NULL;
  if (check(p, TK_IDENT))
    tag = advance(p);

  if (!tag && !check(p, TK_LBRACE))
    expect(p, TK_LBRACE);

  if (!check(p, TK_LBRACE)) {
    bool standalone = check(p, TK_SEMICOLON);
    Type *existing = standalone ? lookup_current_tag(p, tag) : find_tag(p, tag);
    if (existing) {
      check_tag_kind(tag, existing, kind);
      return existing;
    }

    if (!ty)
      ty = new_agg_type(kind);
    ty->record->size = -1;
    push_tag_scope(p, tag, ty);
    return ty;
  }

  if (tag) {
    Type *existing = lookup_current_tag(p, tag);
    if (existing) {
      check_tag_kind(tag, existing, kind);
      if (existing->record->state != RECORD_FORWARD)
        error_tag_redefinition(tag, kind);
      if (ty) {
        if (ty->record->is_packed)
          existing->record->is_packed = true;
        int align = type_align(ty);
        if (align != default_align)
          type_set_align(existing, align);
      }
      ty = existing;
    } else {
      if (!ty)
        ty = new_agg_type(kind);
      push_tag_scope(p, tag, ty);
    }
  } else if (!ty) {
    ty = new_agg_type(kind);
  }

  // Bind the tag before reading members so a self-reference resolves to this
  // definition; also reject a nested redefinition of the same tag.
  ty->record->state = RECORD_DEFINING;
  expect(p, TK_LBRACE);

  // Construct a struct object.
  struct_members(p, ty);
  if (check(p, TK___ATTRIBUTE__)) {
    attribute_list(p, ty, true);
  }

  *defined = true;
  return ty;
}

// struct-decl = struct-union-decl
static Type *struct_decl(Parser *p) {
  bool defined = false;
  Type *ty = struct_union_decl(p, TY_STRUCT, &defined);
  if (!defined)
    return ty;

  Record *record = ty->record;
  int align = type_align(ty);
  // Assign offsets within the struct to members.
  int bits = 0;

  for (Member *mem = record->members; mem; mem = mem->next) {
    int mem_size = type_size(mem->ty);
    if (mem->is_bitfield && mem->bit_width == 0) {
      // Zero-width anonymous bitfield has a special meaning.
      // It affects only alignment.
      bits = align_to(bits, mem_size * 8);
    } else if (mem->is_bitfield) {
      int sz = mem_size;
      if (bits / (sz * 8) != (bits + mem->bit_width - 1) / (sz * 8))
        bits = align_to(bits, sz * 8);

      mem->offset = align_down(bits / 8, sz);
      mem->bit_offset = bits % (sz * 8);
      bits += mem->bit_width;
    } else {
      if (!record->is_packed)
        bits = align_to(bits, mem->align * 8);
      mem->offset = bits / 8;
      bits += mem_size * 8;
    }

    if (!record->is_packed && align < mem->align)
      align = mem->align;
  }

  record->align = align;
  record->size = align_to(bits, align * 8) / 8;
  record->state = RECORD_COMPLETE;
  return ty;
}

// union-decl = struct-union-decl
static Type *union_decl(Parser *p) {
  bool defined = false;
  Type *ty = struct_union_decl(p, TY_UNION, &defined);
  if (!defined)
    return ty;

  Record *record = ty->record;
  // If union, we don't have to assign offsets because they
  // are already initialized to zero. We need to compute the
  // alignment and the size though.
  int align = type_align(ty);
  int size = type_size(ty);
  for (Member *mem = record->members; mem; mem = mem->next) {
    if (align < mem->align)
      align = mem->align;
    int mem_size = type_size(mem->ty);
    if (size < mem_size)
      size = mem_size;
  }
  record->align = align;
  record->size = align_to(size, align);
  record->state = RECORD_COMPLETE;
  return ty;
}

// Find a struct member by name.
static Member *get_struct_member(Type *ty, Token *tok) {
  for (Member *mem = ty->record->members; mem; mem = mem->next) {
    // Anonymous struct member
    if (is_agg_type(mem->ty) && !mem->name) {
      if (get_struct_member(mem->ty, tok))
        return mem;
      continue;
    }

    // Regular struct member
    if (mem->name->len == tok->len &&
        !strncmp(mem->name->loc, tok->loc, tok->len))
      return mem;
  }
  return NULL;
}
// Create a node representing a struct member access, such as foo.bar
// where foo is a struct and bar is a member name.
//
// C has a feature called "anonymous struct" which allows a struct to
// have another unnamed struct as a member like this:
//
//   struct { struct { int a; }; int b; } x;
//
// The members of an anonymous struct belong to the outer struct's
// member namespace. Therefore, in the above example, you can access
// member "a" of the anonymous struct as "x.a".
//
// This function takes care of anonymous structs.
static Node *struct_ref(Node *node, Token *tok) {
  if (node->ty->kind != TY_STRUCT && node->ty->kind != TY_UNION)
    error_tok(node->tok, "not a struct nor a union");

  Type *ty = node->ty;

  for (;;) {
    Member *mem = get_struct_member(ty, tok);
    if (!mem)
      error_tok(tok, "no such member");
    node = new_member_node(node, mem, tok);
    if (mem->name)
      break;
    ty = mem->ty;
  }
  return node;
}

static Node *new_post_inc_dec(Node *node, Token *tok, bool is_inc) {
  Node *r = new_node(is_inc ? ND_POST_INC : ND_POST_DEC, tok);
  r->lhs = node;
  sema_expr(r);
  return r;
}

// postfix-tail = "[" expr "]"
//              | "(" func-args ")"
//              | "." ident
//              | "->" ident
//              | "++"
//              | "--"
//
// The Pratt loop has already consumed the postfix operator.
static Node *parse_postfix(Parser *p, Node *node, Token *tok) {
  switch (tok->kind) {
  case TK_LPAREN:
    return funcall(p, node);
  case TK_LBRACKET: {
    // x[y] is short for *(x+y)
    Node *idx = expr(p);
    expect(p, TK_RBRACKET);
    return new_unary(ND_DEREF, new_binary(ND_ADD, node, idx, tok), tok);
  }
  case TK_DOT: {
    Token *member = advance(p);
    return struct_ref(node, member);
  }
  case TK_ARROW: {
    // x->y is short for (*x).y
    Token *member = advance(p);
    node = new_unary(ND_DEREF, node, tok);
    return struct_ref(node, member);
  }
  case TK_INC:
    return new_post_inc_dec(node, tok, true);
  case TK_DEC:
    return new_post_inc_dec(node, tok, false);
  default:
    error_tok(tok, "invalid postfix operator");
  }
}

// funcall = (assign ("," assign)*)? ")"
static Node *funcall(Parser *p, Node *fn) {
  fn = sema_value(fn);

  Type *fn_ty = unwrap_atomic(fn->ty);
  assert(fn_ty->kind != TY_FUNC);
  if (fn_ty->kind != TY_PTR || fn_ty->ptr.base->kind != TY_FUNC)
    error_tok(fn->tok, "not a function");

  Type *ty = fn_ty->ptr.base;

  Node head = {};
  Node *cur = &head;
  int arg_idx = 0;

  while (!check(p, TK_RPAREN)) {
    if (cur != &head)
      expect(p, TK_COMMA);

    Node *arg = assign(p);
    arg = sema_value(arg);

    if (arg_idx >= ty->func.count && ty->func.kind == FUNC_FIXED)
      error_tok(peek(p), "too many arguments");

    if (arg_idx < ty->func.count) {
      arg = sema_assign_convert(ty->func.params[arg_idx], arg);
    } else if (arg->ty->kind == TY_FLOAT) {
      // If parameter type is omitted (e.g. in "...", it's va function), float
      // arguments are promoted to double.
      arg = new_cast(arg, ty_double);
    } else if (is_integer(arg->ty)) {
      // promote small type to int in va function
      arg = integer_promotion(arg);
    }

    arg_idx++;
    cur = cur->next = arg;
  }

  if (arg_idx < ty->func.count)
    error_tok(peek(p), "too few arguments");

  Token *rparen = expect(p, TK_RPAREN);

  Node *node = new_node(ND_FUNCALL, rparen);
  node->lhs = fn;
  node->func_ty = ty;
  node->ty = ty->func.ret;
  node->args = head.next;
  sema_expr(node);

  return node;
}

// generic-selection = "(" assign "," generic-assoc ("," generic-assoc)* ")"
//
// generic-assoc = type-name ":" assign
//               | "default" ":" assign
// e.g. _Generic(({char a[2];a;}), char [2]:"char [2]",char *: "char
// *",default:"default" );
static Node *generic_selection(Parser *p) {
  Token *start = expect(p, TK_LPAREN);

  Node *ctrl = assign(p);
  ctrl = sema_value(ctrl);

  Type *t1 = unqualified_type(ctrl->ty);
  Node *ret = NULL;

  while (!check(p, TK_RPAREN)) {
    expect(p, TK_COMMA);

    if (consume(p, TK_DEFAULT)) {
      expect(p, TK_COLON);
      Node *node = assign(p);
      if (!ret)
        ret = node;
      continue;
    }

    Type *t2 = typename(p);
    expect(p, TK_COLON);
    Node *node = assign(p);
    if (is_compatible(t1, t2))
      ret = node;
  }

  expect(p, TK_RPAREN);
  if (!ret)
    error_tok(start, "controlling expression type not compatible with"
                     " any generic association type");
  return ret;
}

// primary = "(" "{" stmt+ "}" ")"
//         | "(" expr ")"
//         | "sizeof" "(" type-name ")"
//         | "sizeof" unary
//         | "_Alignof" "(" type-name ")"
//         | "_Alignof" unary
//         | "_Generic" generic-selection
//         | "__builtin_types_compatible_p" "(" type-name, type-name ")"
//         | "__builtin_reg_class" "(" type-name ")" // [chibicc] used in va_arg
//         | "__builtin_alloca" "(" assign ")"
//         | "__builtin_va_start" "(" assign, assign ")"
//         | "__builtin_va_end" "(" assign ")"
//         | ident
//         | str
//         | num
static Node *primary(Parser *p) {
  Token *tok = peek(p);
  Token *start = tok;
  // "(" "{" stmt+ "}" ")"
  if (tok->kind == TK_LPAREN && lookahead(p, 1)->kind == TK_LBRACE) {
    // [GNU] statement expression
    if (!p->fn)
      error_tok(tok, "statement expression used outside of a function");
    Node *node = new_node(ND_STMT_EXPR, tok);
    advance(p);
    advance(p);
    node->body = compound_stmt(p)->body;
    sema_expr(node);
    expect(p, TK_RPAREN);
    return node;
  }
  // "(" expr ")"
  if (tok->kind == TK_LPAREN) {
    advance(p);
    Node *node = expr(p);
    expect(p, TK_RPAREN);
    return node;
  }
  // "sizeof" / "_Alignof" "(" type-name ")" or compound literal, or unary
  if (tok->kind == TK_SIZEOF || tok->kind == TK__ALIGNOF) {
    bool is_sizeof = tok->kind == TK_SIZEOF;
    advance(p);

    if (check(p, TK_LPAREN) && is_typename(p, lookahead(p, 1))) {
      Token *lparen = advance(p);
      Type *ty = typename(p);
      Token *rparen = expect(p, TK_RPAREN);

      if (check(p, TK_LBRACE)) {
        Node *node = parse_compound_literal(p, ty, lparen);
        node = parse_tail(p, node, BP_PREFIX);
        return size_or_align_of_node(node, is_sizeof, tok);
      }

      if (!is_sizeof)
        return new_ulong(type_align(ty), rparen);

      return sizeof_type(p, ty, ty->kind == TY_VLA ? rparen : start);
    }

    Node *node = parse_unary(p);
    return size_or_align_of_node(node, is_sizeof, tok);
  }
  // "_Generic" generic-selection
  if (tok->kind == TK_GENERIC) {
    advance(p);
    return generic_selection(p);
  }

  if (token_equal(tok, "__builtin_types_compatible_p")) {
    advance(p);
    expect(p, TK_LPAREN);
    Type *t1 = typename(p);
    expect(p, TK_COMMA);
    Type *t2 = typename(p);
    expect(p, TK_RPAREN);
    return new_num(is_compatible_unqualified(t1, t2), start);
  }

  if (token_equal(tok, "__builtin_reg_class")) {
    advance(p);
    expect(p, TK_LPAREN);
    Type *ty = typename(p);
    expect(p, TK_RPAREN);

    if (is_integer(ty) || ty->kind == TY_PTR)
      return new_num(0, start);
    if (is_flonum(ty))
      return new_num(1, start);
    return new_num(2, start);
  }

  if (token_equal(tok, "__builtin_alloca")) {
    Node *node = new_node(ND_ALLOCA, tok);
    advance(p);
    expect(p, TK_LPAREN);
    node->lhs = assign(p);
    expect(p, TK_RPAREN);
    sema_expr(node);
    return node;
  }

  if (token_equal(tok, "__builtin_va_start")) {
    Node *node = new_node(ND_VA_START, tok);
    advance(p);
    expect(p, TK_LPAREN);
    node->lhs = sema_value(assign(p));
    expect(p, TK_COMMA);
    node->rhs = sema_value(assign(p)); // unused in LLVM backend
    expect(p, TK_RPAREN);
    sema_expr(node);
    return node;
  }

  if (token_equal(tok, "__builtin_va_end")) {
    Node *node = new_node(ND_VA_END, tok);
    advance(p);
    expect(p, TK_LPAREN);
    node->lhs = sema_value(assign(p));
    expect(p, TK_RPAREN);
    sema_expr(node);
    return node;
  }

  if (token_equal(tok, "__builtin_va_copy")) {
    Node *node = new_node(ND_VA_COPY, tok);
    advance(p);
    expect(p, TK_LPAREN);
    node->lhs = sema_value(assign(p));
    expect(p, TK_COMMA);
    node->rhs = sema_value(assign(p));
    expect(p, TK_RPAREN);
    sema_expr(node);
    return node;
  }

  if (token_equal(tok, "__builtin_compare_and_swap")) {
    Node *node = new_node(ND_CAS, tok);
    advance(p);
    expect(p, TK_LPAREN);
    node->cas_addr = assign(p);
    expect(p, TK_COMMA);
    node->cas_old = assign(p);
    expect(p, TK_COMMA);
    node->cas_new = assign(p);
    expect(p, TK_RPAREN);
    sema_expr(node);
    return node;
  }

  if (token_equal(tok, "__builtin_atomic_exchange")) {
    Node *node = new_node(ND_EXCH, tok);
    advance(p);
    expect(p, TK_LPAREN);
    node->lhs = assign(p);
    expect(p, TK_COMMA);
    node->rhs = assign(p);
    expect(p, TK_RPAREN);
    sema_expr(node);
    return node;
  }

  if (tok->kind == TK_IDENT) {
    // Variable or enum constant
    VarScope *sc = lookup_var(p, tok);
    advance(p);

    if (sc) {
      if (sc->var) {
        // referenced variable is live
        sc->var->is_live = true;
        return new_var_node(sc->var, tok);
      }
      if (sc->enum_ty)
        return new_num(sc->enum_val, tok);
    }

    if (check(p, TK_LPAREN))
      error_tok(tok, "implicit declaration of a function");
    error_tok(tok, "undefined variable");
  }

  if (tok->kind == TK_STR) {
    Obj *var = new_string_literal(p, tok->literal->str, tok->literal->ty, tok);
    // referenced string literal is a anonymous variable and  must be created in
    // global scope
    var->is_live = true;
    advance(p);
    return new_var_node(var, tok);
  }

  if (tok->kind == TK_NUM) {
    Node *node = new_node(ND_NUM, tok);
    node->ty = tok->literal->ty;
    if (is_flonum(tok->literal->ty)) {
      node->fval = tok->literal->fval;
    } else {
      node->val = tok->literal->val;
    }
    sema_expr(node);
    advance(p);
    return node;
  }

  error_tok(tok, "expected a primary expression");
}

static void parse_typedef(Parser *p, Type *basety) {
  bool first = true;

  while (!consume(p, TK_SEMICOLON)) {
    if (!first)
      expect(p, TK_COMMA);
    first = false;

    Declarator decl = declarator(p, basety);
    if (!decl.name)
      error_tok(decl.name_pos, "typedef name omitted");
    if (check(p, TK___ATTRIBUTE__)) {
      decl.ty = copy_type(decl.ty);
      attribute_list(p, decl.ty, false);
    }
    push_scope(p, get_ident(decl.name))->type_def = decl.ty;
  }
}

static void create_param_lvars(Parser *p, Type *fty, ParamDeclArray *params) {
  assert(fty->func.count == params->len);
  for (int i = 0; i < fty->func.count; i++) {
    ParamDecl *param = &params->data[i];
    if (!param->name)
      error_tok(param->name_pos, "parameter name omitted");
    new_lvar(p, get_ident(param->name), fty->func.params[i]);
  }
}

// This function matches gotos or labels-as-values with labels.
//
// We cannot resolve gotos as we parse a function because gotos
// can refer a label that appears later in the function.
// So, we need to do this after we parse the entire function.
static void resolve_goto_labels(FunctionContext *fn) {
  for (Node *x = fn->gotos; x; x = x->goto_next) {
    for (Node *y = fn->labels; y; y = y->goto_next) {
      if (!strcmp(x->label, y->label)) {
        x->unique_label = y->unique_label;
        break;
      }
    }

    if (x->unique_label == NULL)
      error_tok(x->tok + 1, "use of undeclared label");
  }

  fn->gotos = fn->labels = NULL;
}

// Handle a single variable declarator. Called once per declarator in a
// comma-separated top-level declaration list.
static void parse_gvar_decl(Parser *p, VarAttr *attr, Declarator *decl,
                            bool is_global) {
  Type *ty = decl->ty;
  Token *tok = decl->name;
  if (attr->is_inline)
    error_tok(tok, "'inline' can only appear on functions");
  char *name_str = get_ident(tok);
  Obj *var = lookup_symbol(p, tok);
  if (var && var->kind != OBJ_GLOBAL)
    error_tok(tok, "redeclared as a different kind of symbol");
  Linkage linkage = linkage_for_decl(p, tok, attr, var, false);
  if (var) {
    Type *composite = composite_type(var->ty, ty);
    if (!composite)
      error_tok(tok, "conflicting types for %s", name_str);
    if (var->is_tls != attr->is_tls)
      error_tok(tok, "thread-local declaration conflicts with a same name "
                     "non-thread-local "
                     "declaration");
    var->ty = composite;
  } else {
    var = new_gvar(p, name_str, ty);
    var->is_definition = false;
    var->linkage = linkage;
    var->is_tls = attr->is_tls;
    var->tok = tok;
    if (attr->align)
      var->align = attr->align;
    put_symbol(p, var);
  }

  bind_var(p, tok, name_str, var);
  after_declaration(p, var);

  bool has_init = check(p, TK_ASSIGN);
  if (has_init && !is_global)
    error_tok(peek(p), "%s initialized and declared 'extern'", name_str);
  if (has_init && var->init)
    error_tok(peek(p), "redefinition of %s", var->name);
  if (is_global && (!attr->is_extern || has_init)) {
    if (!var->is_definition || has_init)
      var->tok = tok;
    var->is_definition = true;
  }

  if (is_global && !attr->is_extern && !has_init &&
      var->linkage == LINK_INTERNAL && is_incomplete_type(var->ty))
    error_tok(tok, "tentative definition of %s has incomplete type", name_str);

  if (has_init) {
    advance(p);
    gvar_initializer(p, var);
  }

  var->is_live = true;
}

// asm-label = "asm" "(" <string> ")"
static void parse_asm_label(Parser *p, Obj *fn) {
  expect(p, TK_LPAREN);
  Token *tok = peek(p);
  if (!check(p, TK_STR)) {
    error_tok(tok, "expect string as the asm-label");
  }
  fn->asm_label = tok->literal->str;
  advance(p);
  expect(p, TK_RPAREN);
}

// Handle a single function declarator. If the declarator is followed by
// '{' (a definition), parses the function body.
// Returns false if a function definition was parsed.
static bool parse_func_decl(Parser *p, VarAttr *attr, Declarator *decl) {
  Type *ty = decl->ty;
  Token *tok = peek(p);
  Token *name_tok = decl->name;
  bool is_def = tok->kind == TK_LBRACE;
  char *name_str = get_ident(name_tok);
  Obj *fn = lookup_symbol(p, name_tok);
  if (fn && fn->kind != OBJ_FUNCTION)
    error_tok(tok, "redeclared %s as a different kind of symbol", name_str);
  Linkage linkage = linkage_for_decl(p, name_tok, attr, fn, true);
  if (fn) {
    if (no_proto_def_conflicts(fn->ty, fn->is_definition, ty, is_def))
      error_tok(name_tok, "conflicting types for %s", name_str);
    // Prefer the definition's type to keep its parameter qualifiers.
    Type *composite =
        is_def ? composite_type(ty, fn->ty) : composite_type(fn->ty, ty);
    if (!composite)
      error_tok(name_tok, "conflicting types for %s", name_str);
    if (fn->is_definition && is_def)
      error_tok(tok, "redefinition of %s", name_str);
    fn->is_definition = fn->is_definition || is_def;
    fn->is_inline = fn->is_inline || attr->is_inline;
    fn->ty = composite;
  } else {
    fn = new_gvar(p, name_str, ty);
    fn->kind = OBJ_FUNCTION;
    fn->fn = NULL;
    fn->tok = name_tok;
    fn->is_definition = is_def;
    fn->linkage = linkage;
    fn->is_inline = attr->is_inline;
    fn->is_inline_internal =
        attr->is_inline && !attr->is_extern && !attr->is_static;
    put_symbol(p, fn);
  }
  bind_var(p, name_tok, name_str, fn);
  after_declaration(p, fn);

  if (!check(p, TK_LBRACE)) {
    return true;
  }

  // Function definition
  assert(fn->is_definition);
  Type *fty = fn->ty;
  fn->is_live = true;

  // Allocate Function data before parameters; prototypes keep fn == NULL.
  if (!fn->fn)
    fn->fn = calloc(1, sizeof(Function));
  Function *func = fn->fn;

  FunctionContext fn_ctx = {.obj = fn};
  FunctionContext *prev_fn = p->fn;
  p->fn = &fn_ctx;
  enter_scope(p);
  if (is_large_agg_type(fty->func.ret))
    new_lvar(p, "", pointer_to(fty->func.ret));
  // Use decl->ty rather than fty so parameter locals keep the definition's
  // declared types instead of the composite type.
  create_param_lvars(p, decl->ty, &decl->params);
  func->param_count = func->locals.len;
  expect(p, TK_LBRACE);

  Token *body_tok = peek(p);
  Obj *func_name_str = new_string_literal(
      p, fn->name, array_of(ty_char, strlen(fn->name) + 1), body_tok);
  push_scope(p, "__func__")->var = func_name_str;
  push_scope(p, "__FUNCTION__")->var = func_name_str;
  func->body = compound_stmt(p);
  leave_scope(p);
  resolve_goto_labels(&fn_ctx);
  p->fn = prev_fn;
  return false;
}

// Complete and validate tentative definitions once the whole translation
// unit has been parsed and all declarations have been merged.
static void finalize_tentative_definitions(TranslationUnit *tu) {
  for (Obj *var = tu->globals; var; var = var->next) {
    if (var->kind != OBJ_GLOBAL || var->linkage == LINK_NONE)
      continue;
    if (!var->is_definition || var->init)
      continue;

    Type *ty = var->ty;
    // Only external tentative arrays with a missing bound are completed.
    if (var->linkage == LINK_EXTERNAL && ty->kind == TY_ARRAY &&
        ty->array.len < 0) {
      var->ty = array_of(ty->array.elem, 1);
      ty = var->ty;
    }

    if (is_incomplete_type(ty))
      error_tok(var->tok, "tentative definition of %s has incomplete type",
                var->name);

    // Preserve existing -fcommon/TLS behavior.
    var->is_tentative = !var->is_tls;
  }
}

static void declare_builtin_symbols(void) {
  {
  }
}

void parse(TranslationUnit *tu) {
  hashmap_clear(&tu->symbols);
  Scope global_scope = {};
  Parser parser = {
      .tu = tu,
      .tok = tu->tokens.data,
      .scope = &global_scope,
      .unique_id = 0,
      .fn = NULL,
  };
  Parser *p = &parser;
  tu->globals = NULL;
  declare_builtin_symbols();

  while (!check(p, TK_EOF)) {
    VarAttr attr = {};
    Type *basety = declspec(p, &attr);

    if (attr.is_typedef) {
      parse_typedef(p, basety);
      continue;
    }

    declaration(p, basety, &attr, true);
  }

  finalize_tentative_definitions(tu);
}
