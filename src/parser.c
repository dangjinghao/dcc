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
  VlaScope *vla_entry; // Active VLA chain on scope entry.
};

// Variable attributes such as typedef or extern.
typedef struct {
  bool is_typedef;
  bool is_static;
  bool is_extern;
  bool is_inline;
  bool is_tls;
  Token *noreturn_tok;
  // GNU noreturn/__noreturn__ is tracked separately so it does not widen
  // the strict _Noreturn placement diagnostics.
  Token *gnu_noreturn_tok;
  int align;
  bool is_packed;
  Visibility visibility;
  Token *visibility_tok;
  InlinePolicy inline_policy;
  Token *inline_tok;
} VarAttr;

// Parameter declaration names belong to the declarator being parsed, not to
// the shared Type graph. Definition bodies reuse these objects as locals.
typedef struct ParamDecl ParamDecl;
struct ParamDecl {
  Token *name;
  Token *name_pos;
  // C11 6.7.6.2 [*] is only valid in a prototype, not a definition.
  Token *star;
  // Placeholder bound while parsing the parameter list; promoted to a real
  // local only if this declarator turns out to be a function definition.
  Obj *var;
  Type *vla; // First VLA before parameter adjustment, if any.
};

ARRAY_DEFINE(ParamDeclArray, ParamDecl, param_decl_array_push, 8)
ARRAY_DEFINE(TypeArray, Type *, type_array_push, 8)

// Parsing context for one parameter declarator. C11 6.7.6.2 restricts [*],
// type qualifiers and 'static' to function parameter arrays (qualifiers and
// 'static' only on the outermost array derivation).
typedef struct {
  Token *star;
  Type *qualified_array;
  Token *qualified_tok;
} ParamContext;

// Declarator separates the declared name and parameter names from Type.
typedef struct {
  Type *ty;
  Token *name;
  Token *name_pos;
  ParamDeclArray params;
  // Function prototype scope of the final parameter list, reused as the
  // function body's outer scope for definitions.
  Scope *param_scope;
  // Locals created while parsing parameters; attached only for definitions.
  ObjArray param_locals;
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
  Stmt *node;
  VlaScope *vla; // Active VLA chain at break/continue destination.
};

typedef struct {
  char *label;
  Token *tok;
  char **unique_label;
  GotoStmt *goto_stmt; // NULL for labels-as-values.
} PendingGoto;

ARRAY_DEFINE(PendingGotoArray, PendingGoto, pending_goto_array_push, 8)

typedef struct {
  Obj *owner;
  Obj *object;
} InlineObject;

ARRAY_DEFINE(InlineObjectArray, InlineObject, inline_object_push, 8)

// Context for the function definition currently being parsed.
typedef struct {
  Obj *obj;
  PendingGotoArray gotos;
  LabelStmt *labels;
  ControlContext *control;
  VlaScope *vla_head; // Newest active local VLA declaration.
} FunctionContext;

typedef struct Parser Parser;
struct Parser {
  TranslationUnit *tu;
  Token *tok;
  Scope *scope;
  int unique_id;
  FunctionContext *fn;
  InlineObjectArray inline_objects;
  // Parameter whose declarator is being parsed; nested parameter lists
  // temporarily replace it so their [*] does not attach to the outer one.
  ParamContext *param;
  // Dummy trial parses inside parenthesized declarators must not record
  // parameter-array restrictions twice.
  int trial_depth;
  // Temporary local collection for the parameter list being parsed.
  ObjArray *param_locals;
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

// Skip balanced GNU attribute lists (and asm labels when requested) in
// lookahead without parsing them or producing diagnostics. Stop at EOF so
// malformed input never advances past it.
static Token *skip_attribute_lists(Token *tok, bool allow_asm) {
  while (tok->kind == TK___ATTRIBUTE__ || (allow_asm && tok->kind == TK_ASM)) {
    tok++;
    if (tok->kind != TK_LPAREN)
      break;
    int depth = 0;
    do {
      if (tok->kind == TK_LPAREN)
        depth++;
      else if (tok->kind == TK_RPAREN)
        depth--;
      if (tok->kind == TK_EOF)
        return tok;
      tok++;
    } while (depth > 0);
  }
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
#define KEYWORD(kw, str)                                                       \
  case kw:                                                                     \
    return str;
#define PUNCTUATOR(punct, str)                                                 \
  case punct:                                                                  \
    return str;
#include "tokens.def"
#undef KEYWORD
#undef PUNCTUATOR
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
static void check_tag_kind(Token *tag, Type *ty, TypeKind kind);
static void error_tag_redefinition(Token *tag, TypeKind kind);
static Declarator type_suffix(Parser *p, Declarator decl);
static Declarator declarator(Parser *p, Type *ty);
static Declarator declarator_inner(Parser *p, Declarator decl);
static Stmt *declaration(Parser *p, Type *basety, VarAttr *attr,
                         bool is_global);
static void array_initializer2(Parser *p, Initializer *init, int i);
static void struct_initializer2(Parser *p, Initializer *init, Member *mem);
static void initializer2(Parser *p, Initializer *init);
static Expr *lvar_initializer(Parser *p, Obj *var);
static void gvar_initializer(Parser *p, Obj *var);
static Stmt *compound_stmt(Parser *p);
static Stmt *stmt(Parser *p);
static Stmt *expr_stmt(Parser *p);
static Expr *expr(Parser *p);
static int64_t const_expr(Parser *p);
static void static_assert_decl(Parser *p);
static Expr *assign(Parser *p);
static Expr *parse_expr(Parser *p, int min_bp);
static Expr *parse_tail(Parser *p, Expr *lhs, int min_bp);
static Expr *parse_infix(Parser *p, Expr *lhs, Token *tok, int min_bp);
static Expr *parse_prefix(Parser *p, bool allow_cast);
static Expr *parse_postfix(Parser *p, Expr *lhs, Token *tok);
static Expr *parse_unary(Parser *p);
static Expr *conditional(Parser *p);
static Member *get_struct_member(Type *ty, Token *tok);
static Type *struct_decl(Parser *p);
static Type *union_decl(Parser *p);
static Expr *funcall(Parser *p, Expr *node);
static Expr *primary(Parser *p);
static void parse_typedef(Parser *p, Type *basety, VarAttr *attr);
static void parse_gvar_decl(Parser *p, VarAttr *attr, Declarator *decl,
                            bool is_global);
static bool parse_func_decl(Parser *p, VarAttr *attr, Declarator *decl,
                            bool is_global);
static void attribute_list(Parser *p, Type *ty, bool record_definition,
                           VarAttr *attr);
static void parse_asm_label(Parser *p, Obj *fn);
static char *get_ident(Token *tok);

static int align_down(int n, int align) {
  return align_to(n - align + 1, align);
}

static int64_t align_to64(int64_t n, int64_t align) {
  return (n + align - 1) / align * align;
}

// Maximum alignment supported by the implementation.
#define MAX_OBJ_ALIGN (1 << 28)

static int check_alignment(int64_t val, Token *tok, bool allow_zero) {
  if (val < 0 || val > MAX_OBJ_ALIGN ||
      (val == 0 ? !allow_zero : (val & (val - 1)) != 0))
    error_tok(tok, "invalid alignment");
  return (int)val;
}

static int checked_size(int64_t size, Token *tok, char *what) {
  if (size < 0 || size > INT_MAX)
    error_tok(tok, "%s is too large", what);
  return (int)size;
}

static int checked_array_len(int64_t len, Type *elem, Expr *expr) {
  Token *tok = expr->tok;
  if (len < 0 && !is_unsigned(expr->ty))
    error_tok(tok, "negative array size");
  checked_size(len, tok, "array");
  int elem_size = type_size(elem);
  if (elem_size > 0 && len > INT_MAX / elem_size)
    error_tok(tok, "array is too large");
  return (int)len;
}

static void enter_scope(Parser *p) {
  Scope *sc = calloc(1, sizeof(Scope));
  sc->next = p->scope;
  if (p->fn)
    sc->vla_entry = p->fn->vla_head;
  p->scope = sc;
}

static void leave_scope(Parser *p) {
  if (p->fn)
    p->fn->vla_head = p->scope->vla_entry;
  p->scope = p->scope->next;
}

// A jump is legal when the destination VLA chain is an ancestor of source.
// If exited is non-NULL, it receives the oldest VLA left by the jump.
static bool vla_jump_legal(VlaScope *target, VlaScope *source,
                           VlaScope **exited) {
  VlaScope *oldest = NULL;
  while (source && source != target) {
    oldest = source;
    source = source->parent;
  }
  if (source != target)
    return false;
  if (exited)
    *exited = oldest;
  return true;
}

// Oldest VLA on source chain that is not active on target chain.
static VlaScope *vla_oldest_exited(VlaScope *source, VlaScope *target) {
  VlaScope *oldest = NULL;
  return vla_jump_legal(target, source, &oldest) ? oldest : NULL;
}

static VlaScope *scope_vla_restore(Parser *p) {
  if (!p->fn)
    return NULL;
  return vla_oldest_exited(p->fn->vla_head, p->scope->vla_entry);
}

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

// Allocate each concrete statement type with its common header initialized.
#define X(K, T, F)                                                             \
  static T *new_##F(Token *tok) {                                              \
    T *node = calloc(1, sizeof(T));                                            \
    node->base.kind = K;                                                       \
    node->base.tok = tok;                                                      \
    return node;                                                               \
  }
STMT_KINDS(X)
#undef X

static Expr *new_binary_node(BinaryOp op, Expr *lhs, Expr *rhs, Token *tok) {
  BinaryExpr *node;
  if (is_compound_assign_op(op)) {
    CompoundAssignExpr *compound = new_compound_assign_expr(tok);
    node = &compound->base;
  } else {
    node = new_binary_expr(tok);
  }
  node->base.binary_op = op;
  node->lhs = lhs;
  node->rhs = rhs;
  return &node->base;
}

static Expr *new_binary(BinaryOp op, Expr *lhs, Expr *rhs, Token *tok) {
  Expr *node = new_binary_node(op, lhs, rhs, tok);
  sema_expr(node);
  return node;
}

static Expr *new_unary(UnaryOp op, Expr *expr, Token *tok) {
  UnaryExpr *node = new_unary_expr(tok);
  node->base.unary_op = op;
  node->lhs = expr;
  sema_expr(&node->base);
  return &node->base;
}

static Expr *new_member_node(Expr *lhs, Member *mem, Token *tok) {
  MemberExpr *node = new_member_expr(tok);
  node->lhs = lhs;
  node->member = mem;
  sema_expr(&node->base);
  return &node->base;
}

static Stmt *make_expr_stmt(Expr *expr, Token *tok) {
  ExprStmt *node = new_expr_stmt(tok);
  node->expr = expr;
  sema_stmt(&node->base);
  return &node->base;
}

static Expr *new_seq(Token *tok) {
  SeqExpr *node = new_seq_expr(tok);
  node->_seq = calloc(1, sizeof(ExprSeq));
  if (!node->_seq)
    error("out of memory");
  return &node->base;
}

static void seq_add_node(Expr *seq_node, Expr *expr) {
  SeqExpr *seq = as_seq_expr(seq_node);
  seq_push(seq->_seq, expr);
}

// used to represent some basic int type constant value
static Expr *new_num(int val, Token *tok) {
  IntegerExpr *node = new_integer_expr(tok);
  node->val = (uint64_t)val;
  node->base.ty = ty_int;
  sema_expr(&node->base);
  return &node->base;
}

// used to represent some ulong type constant value
static Expr *new_ulong(unsigned long val, Token *tok) {
  IntegerExpr *node = new_integer_expr(tok);
  node->val = val;
  node->base.ty = ty_ulong;
  sema_expr(&node->base);
  return &node->base;
}

static Expr *new_var_node(Obj *var, Token *tok) {
  VarExpr *node = new_var_expr(tok);
  node->var = var;
  sema_expr(&node->base);
  return &node->base;
}

static Expr *new_vla_ptr(Obj *var, Token *tok) {
  VlaPtrExpr *node = new_vla_ptr_expr(tok);
  node->var = var;
  sema_expr(&node->base);
  return &node->base;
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
    if (var->kind == OBJ_LOCAL && sc->var)
      error_tok(tok, "redefinition of %s", name);
    if (sc->var != var)
      error_tok(tok, "redeclared as a different kind of symbol");
    return;
  }
  push_scope(p, name)->var = var;
}

// A block-scope typedef or enum constant must not replace a same-scope
// variable or parameter.
static void reject_block_var_conflict(Parser *p, Token *tok, char *name) {
  if (p->scope->next == NULL)
    return;
  VarScope *sc = lookup_current_scope(p, name);
  if (sc && sc->var)
    error_tok(tok, "redeclared as a different kind of symbol");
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

// GNU compatibility: a file-scope static array with a missing bound and a
// complete element type may be completed by a later declaration/initializer.
static bool is_completable_array_type(Type *ty) {
  if (ty->kind != TY_ARRAY || ty->array.len >= 0)
    return false;
  for (;;) {
    Type *elem = ty->array.elem;
    TypeKind elem_kind = type_kind(elem);
    if (elem_kind == TY_ARRAY) {
      if (elem->array.len < 0)
        return false;
      ty = elem;
      continue;
    }
    return elem_kind != TY_FUNC && elem_kind != TY_VLA &&
           elem_kind != TY_VOID && !is_incomplete_type(elem);
  }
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

static Obj *new_lvar(Parser *p, Token *name_tok, Type *ty) {
  char *name = name_tok ? get_ident(name_tok) : "";
  Obj *var = new_var(name, ty, OBJ_LOCAL);
  if (p->param_locals)
    obj_array_push(p->param_locals, var);
  else if (p->fn)
    obj_array_push(&p->fn->obj->fn->locals, var);
  if (name_tok)
    bind_var(p, name_tok, name, var);
  return var;
}

// Reserve sizes for later bounds such as int a[][n], int b[sizeof *a].
static Type *reserve_param_vla(Parser *p, Type *ty) {
  Type *first = NULL;
  for (; ty; ty = type_base(ty)) {
    if (ty->kind != TY_VLA)
      continue;
    if (!first)
      first = ty;
    if (!ty->vla.size)
      ty->vla.size = new_lvar(p, NULL, ty_ulong);
  }
  return first;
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
  Obj *var = new_gvar(p, new_unique_name(p), ty);
  if (p->fn && is_inline_definition(p->fn->obj))
    inline_object_push(&p->inline_objects, (InlineObject){p->fn->obj, var});
  return var;
}

static Obj *new_string_literal(Parser *p, char *str, Type *ty, Token *tok) {
  Obj *var = new_anon_gvar(p, ty);
  var->init = new_string_literal_initializer(ty, str, tok);
  sema_static_initializer(var->init);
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

static void reject_noreturn(Token *tok) {
  if (tok)
    error_tok(tok, "'_Noreturn' can only appear on functions");
}

static void warn_ignored_noreturn(Parser *p, Token *tok) {
  if (tok && !p->trial_depth)
    warn_tok(tok, "'noreturn' attribute ignored");
}

static void warn_ignored_inline(Parser *p, InlinePolicy policy, Token *tok) {
  if (!tok || p->trial_depth)
    return;
  warn_tok(tok, "'%s' attribute ignored",
           policy == INLINE_ALWAYS ? "always_inline" : "noinline");
}

// Merge GNU inline attributes: same values are harmless, while a conflict
// follows Clang and keeps noinline.
static InlinePolicy merge_inline_policy(Parser *p, InlinePolicy old,
                                        InlinePolicy policy, Token *tok) {
  if (policy == INLINE_DEFAULT)
    return old;
  if (old == INLINE_DEFAULT || old == policy)
    return policy;
  if (!p->trial_depth)
    warn_tok(tok, "'always_inline' and 'noinline' attributes conflict; "
                  "using 'noinline'");
  return INLINE_NEVER;
}

static void set_inline_policy(Parser *p, VarAttr *attr, InlinePolicy policy,
                              Token *tok) {
  if (!attr) {
    warn_ignored_inline(p, policy, tok);
    return;
  }
  attr->inline_policy =
      merge_inline_policy(p, attr->inline_policy, policy, tok);
  attr->inline_tok = tok;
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
  Token *auto_register_tok = NULL;

  while (is_typename(p, peek(p))) {
    Token *tok = peek(p);

    if (tok->kind == TK___ATTRIBUTE__) {
      attribute_list(p, copy_type(ty), false, attr);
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
      else {
        // C11 6.7.1: at most one _Thread_local, and it may not be combined
        // with auto or register in either order.
        if (attr->is_tls)
          error_tok(tok, "duplicate '_Thread_local'");
        if (auto_register_tok)
          error_tok(tok, "'_Thread_local' may not be used with '%s'",
                    token_kind_str(auto_register_tok->kind));
        attr->is_tls = true;
      }

      if (attr->is_typedef &&
          (attr->is_tls ||
           attr->is_static + attr->is_extern + attr->is_inline > 1))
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

    // These keywords are recognized but ignored unless paired with TLS.
    if (check(p, TK_AUTO) || check(p, TK_REGISTER)) {
      Token *storage = advance(p);
      if (attr && attr->is_tls)
        error_tok(storage, "'_Thread_local' may not be used with '%s'",
                  token_kind_str(storage->kind));
      if (!auto_register_tok)
        auto_register_tok = storage;
      continue;
    }

    if (consume(p, TK__NORETURN)) {
      if (!attr)
        error_tok(tok, "'_Noreturn' can only appear on functions");
      attr->noreturn_tok = tok;
      continue;
    }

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

      int align;
      if (is_typename(p, peek(p))) {
        Token *ty_tok = peek(p);
        Type *ty = typename(p);
        if (is_incomplete_enum_type(ty))
          error_tok(ty_tok, "incomplete enum type");
        align = type_align(ty);
      } else {
        align = check_alignment(const_expr(p), tok, true);
      }
      expect(p, TK_RPAREN);
      if (attr->align < align)
        attr->align = align;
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

  if (attr && (attr->is_typedef || check(p, TK_SEMICOLON))) {
    reject_noreturn(attr->noreturn_tok);
    if (attr->is_typedef)
      warn_ignored_noreturn(p, attr->gnu_noreturn_tok);
    if (attr->inline_policy != INLINE_DEFAULT)
      warn_ignored_inline(p, attr->inline_policy, attr->inline_tok);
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
  ParamContext *saved_param = p->param;
  p->param = NULL;
  ObjArray param_locals = {};
  ObjArray *saved_locals = p->param_locals;
  p->param_locals = &param_locals;

  enter_scope(p);
  Scope *param_scope = p->scope;

  while (!check(p, TK_RPAREN)) {
    if (param_types.len > 0) {
      expect(p, TK_COMMA);
      if (check(p, TK_RPAREN))
        error_tok(peek(p), "expected parameter declaration");
    }

    if (check(p, TK_ELLIPSIS)) {
      is_variadic = true;
      advance(p);
      break;
    }

    Type *ty2 = declspec(p, NULL);
    ParamDecl pd = {};
    ParamContext ctx = {};
    p->param = &ctx;
    Declarator param = declarator(p, ty2);
    p->param = NULL;
    if (ctx.qualified_array && ctx.qualified_array != param.ty)
      error_tok(ctx.qualified_tok,
                "type qualifiers and 'static' are only allowed in the "
                "outermost parameter array");
    pd.star = ctx.star;
    if (check(p, TK___ATTRIBUTE__)) {
      param.ty = copy_type(param.ty);
      attribute_list(p, param.ty, false, NULL);
    }

    Type *adjusted = type_decay(param.ty);
    type_array_push(&param_types, adjusted);
    pd.name = param.name;
    pd.name_pos = param.name_pos;
    if (param.name) {
      // Bind after the declarator so earlier parameters are visible to later
      // ones, but a parameter is not visible to itself.
      pd.var = new_var(get_ident(param.name), adjusted, OBJ_LOCAL);
      bind_var(p, param.name, pd.var->name, pd.var);
    }
    pd.vla = reserve_param_vla(p, param.ty);
    param_decl_array_push(&param_decls, pd);
  }

  FuncKind func_kind = is_variadic           ? FUNC_VARIADIC
                       : param_types.len > 0 ? FUNC_FIXED
                                             : FUNC_NO_PROTO;
  ty = func_type(ty, param_types.data, param_types.len, func_kind);
  expect(p, TK_RPAREN);
  p->param = saved_param;
  p->param_locals = saved_locals;
  leave_scope(p);
  return (Declarator){.ty = ty,
                      .params = param_decls,
                      .param_scope = param_scope,
                      .param_locals = param_locals};
}

// Keep the first array that carried qualifiers or 'static'; after the full
// declarator is built it must equal the parameter type (the outermost array).
static void record_param_array(Parser *p, Type *ty, Token *tok) {
  if (!p->param || p->trial_depth || !tok || p->param->qualified_array)
    return;
  p->param->qualified_array = ty;
  p->param->qualified_tok = tok;
}

// array-dimensions = ("static" | type-qualifier)* [expr]? "]"
// type-suffix
static Declarator array_dimensions(Parser *p, Declarator decl) {
  if (is_incomplete_enum_type(decl.ty))
    error_tok(peek(p), "array type has incomplete element type");

  int quals = 0;
  bool is_static = false;
  Token *qual_tok = NULL;
  for (;;) {
    if (check(p, TK_STATIC)) {
      if (!qual_tok)
        qual_tok = peek(p);
      advance(p);
      is_static = true;
      continue;
    }
    Token *tok = peek(p);
    int q = consume_quals(p);
    if (!q)
      break;
    if (!qual_tok)
      qual_tok = tok;
    quals |= q;
  }

  if (qual_tok && !p->param)
    error_tok(qual_tok,
              "type qualifiers and 'static' are only allowed in function "
              "parameter arrays");

  // [*] is the C11 unspecified-size VLA only when '*' is directly followed
  // by ']'; [*p] remains an ordinary array length expression.
  if (check(p, TK_STAR) && lookahead(p, 1)->kind == TK_RBRACKET) {
    Token *star = advance(p);
    expect(p, TK_RBRACKET);
    if (is_static)
      error_tok(star, "static array size '*' is not allowed");
    if (!p->param)
      error_tok(star, "array size '*' is only allowed in function prototypes");
    if (!p->trial_depth && !p->param->star)
      p->param->star = star;
    Declarator base = type_suffix(p, decl);
    Type *ty = vla_of(base.ty, NULL);
    ty->quals = quals;
    record_param_array(p, ty, qual_tok);
    return (Declarator){.ty = ty};
  }

  if (consume(p, TK_RBRACKET)) {
    if (is_static)
      error_tok(qual_tok, "static array size is missing");
    Declarator base = type_suffix(p, decl);
    Type *ty = array_of(base.ty, -1);
    ty->quals = quals;
    record_param_array(p, ty, qual_tok);
    return (Declarator){.ty = ty};
  }

  Expr *expr = conditional(p);
  expect(p, TK_RBRACKET);
  Declarator base = type_suffix(p, decl);
  Type *ty = base.ty;

  int64_t raw_len = 0;
  EvalFailure failure = {};
  EvalStatus st = eval_array_len(expr, &raw_len, &failure);
  if (st == EVAL_INVALID)
    eval_error_reason(failure.node ? failure.node : expr, failure.reason);
  int len = st == EVAL_OK ? checked_array_len(raw_len, ty, expr) : -1;
  Type *arr;
  if (ty->kind == TY_VLA || st == EVAL_NOT_CONSTANT)
    arr = vla_of(ty, expr);
  else
    arr = array_of(ty, len);
  arr->quals = quals;
  record_param_array(p, arr, qual_tok);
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

// pointers = (attribute* "*" (type-qualifier)*)*
// Only attributes directly before '*' are accepted here, including at the
// start of a grouped declarator such as int (ATTR *)(void).
static Type *pointers(Parser *p, Type *ty) {
  for (;;) {
    if (check(p, TK___ATTRIBUTE__) &&
        skip_attribute_lists(peek(p), false)->kind == TK_STAR)
      attribute_list(p, copy_type(ty), false, NULL);
    if (!consume(p, TK_STAR))
      break;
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

// A "(...)" suffix with no name is a function type, not a grouped declarator.
static bool is_grouped_declarator(Parser *p, bool allow_abstract) {
  if (!check(p, TK_LPAREN))
    return false;
  if (!allow_abstract)
    return true;
  Token *tok = skip_attribute_lists(lookahead(p, 1), false);
  return tok->kind != TK_RPAREN && tok->kind != TK_ELLIPSIS &&
         !is_typename(p, tok);
}

// declarator = pointers ("(" ident ")" | "(" declarator ")" | ident)
// type-suffix
static Declarator declarator_inner(Parser *p, Declarator decl) {
  Type *base_ty = decl.ty;
  Type *ty = pointers(p, base_ty);
  if (ty != base_ty) {
    decl.params = (ParamDeclArray){};
    decl.param_scope = NULL;
    decl.param_locals = (ObjArray){};
  }
  decl.ty = ty;

  if (is_grouped_declarator(p, p->param != NULL)) {
    Token *start = peek(p);
    Type dummy = {};
    p->trial_depth++;
    p->tok = start + 1;
    declarator_inner(p, (Declarator){.ty = &dummy});
    p->trial_depth--;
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

  if (is_grouped_declarator(p, true)) {
    Token *start = peek(p);
    Type dummy = {};
    p->trial_depth++;
    p->tok = start + 1;
    abstract_declarator(p, &dummy);
    p->trial_depth--;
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

  bool has_body = check(p, TK_LBRACE);
  bool standalone = !has_body && check(p, TK_SEMICOLON);
  if (!has_body && !tag)
    expect(p, TK_LBRACE);

  Type *ty = NULL;
  if (tag) {
    Type *existing = (has_body || standalone) ? lookup_current_tag(p, tag)
                                              : find_tag(p, tag);
    if (existing) {
      check_tag_kind(tag, existing, TY_ENUM);
      if (has_body && existing->enumeration->state != TAG_FORWARD)
        error_tag_redefinition(tag, TY_ENUM);
      ty = existing;
    } else {
      ty = enum_type();
      ty->enumeration->tag = tag;
      push_tag_scope(p, tag, ty);
    }
  } else {
    ty = enum_type();
  }

  if (!has_body)
    return ty;

  // Bind the tag before reading the list so self-references remain incomplete
  // and nested definitions are rejected as redefinitions.
  ty->enumeration->state = TAG_DEFINING;
  expect(p, TK_LBRACE);

  // Read an enum-list.
  int i = 0;
  int val = 0;
  bool increment = false;
  bool has_negative = false;
  while (!consume_end(p)) {
    if (i++ > 0)
      expect(p, TK_COMMA);

    Token *name_tok = peek(p);
    char *name = get_ident(name_tok);
    reject_block_var_conflict(p, name_tok, name);
    advance(p);

    if (consume(p, TK_ASSIGN)) {
      val = const_expr(p);
    } else if (increment) {
      if (val == INT32_MAX)
        error_tok(name_tok, "integer overflow in enumerator");
      val++;
    }
    increment = true;
    if (val < 0)
      has_negative = true;

    VarScope *sc = push_scope(p, name);
    sc->enum_ty = ty;
    sc->enum_val = val;
  }

  // Match GCC/Clang: enums with any negative value use int, otherwise uint.
  ty->enumeration->integer_ty = has_negative ? ty_int : ty_uint;
  ty->enumeration->state = TAG_COMPLETE;
  return ty;
}

// typeof-specifier = "(" (expr | typename) ")"
static Type *typeof_specifier(Parser *p) {
  expect(p, TK_LPAREN);

  Type *ty;
  if (is_typename(p, peek(p))) {
    ty = typename(p);
  } else {
    Expr *node = expr(p);
    ty = node->ty;
  }
  expect(p, TK_RPAREN);
  return ty;
}

static bool obj_in_array(ObjArray *arr, Obj *obj) {
  for (size_t i = 0; i < arr->len; i++)
    if (arr->data[i] == obj)
      return true;
  return false;
}

// Generate code for computing a VLA size.
static void compute_vla_size_impl(Parser *p, Expr *seq, Type *ty, Token *tok,
                                  ObjArray *computed) {
  switch (ty->kind) {
  case TY_PTR:
    compute_vla_size_impl(p, seq, ty->ptr.base, tok, computed);
    return;
  case TY_ARRAY:
    compute_vla_size_impl(p, seq, ty->array.elem, tok, computed);
    return;
  case TY_ATOMIC:
    compute_vla_size_impl(p, seq, ty->atomic.value, tok, computed);
    return;
  case TY_VLA:
    break;
  default:
    return;
  }

  if (!ty->vla.len)
    error_tok(tok, "array size '*' requires a runtime size");

  if (computed && ty->vla.size && obj_in_array(computed, ty->vla.size))
    return;

  Type *elem = ty->vla.elem;
  compute_vla_size_impl(p, seq, elem, tok, computed);

  Expr *base_sz;
  if (elem->kind == TY_VLA)
    base_sz = new_var_node(elem->vla.size, tok);
  else
    base_sz = new_num(type_size(elem), tok);

  Obj *size;
  if (computed && ty->vla.size)
    size = ty->vla.size;
  else {
    size = new_lvar(p, NULL, ty_ulong);
    ty->vla.size = size;
  }
  Expr *expr = new_binary(BO_ASSIGN, new_var_node(size, tok),
                          new_binary(BO_MUL, ty->vla.len, base_sz, tok), tok);
  seq_add_node(seq, expr);
  if (computed)
    obj_array_push(computed, size);
}

static void compute_vla_size(Parser *p, Expr *seq, Type *ty, Token *tok) {
  compute_vla_size_impl(p, seq, ty, tok, NULL);
}

// Shared checks for sizeof/_Alignof applied to a type name or expression.
static void check_size_align_type(Token *tok, Type *ty, bool is_sizeof) {
  if (is_incomplete_enum_type(ty))
    error_tok(tok, "incomplete enum type");
  if (!is_incomplete_type(ty))
    return;
  error_tok(tok, is_sizeof
                     ? "invalid application of 'sizeof' to incomplete type"
                     : "invalid application of '_Alignof' to incomplete type");
}

static Expr *sizeof_type(Parser *p, Type *ty, Token *tok) {
  if (ty->kind != TY_VLA)
    return new_ulong(type_size(ty), tok);

  if (ty->vla.size)
    return new_var_node(ty->vla.size, tok);

  Expr *seq = new_seq(tok);
  compute_vla_size(p, seq, ty, tok);
  Expr *rhs = new_var_node(ty->vla.size, tok);
  seq_add_node(seq, rhs);
  sema_expr(seq);
  return seq;
}

static Expr *new_alloca(Expr *sz, VlaScope *vla) {
  AllocaExpr *node = new_alloca_expr(sz->tok);
  node->lhs = sz;
  node->vla = vla;
  sema_expr(&node->base);
  return &node->base;
}

// (asm-labels | attribute)*
static void after_declaration(Parser *p, Obj *var, VarAttr *prefix) {
  // Postfix attributes belong only to this declarator; copy the prefix first.
  VarAttr attr = {};
  if (prefix)
    attr = *prefix;
  while (true) {
    if (consume(p, TK_ASM)) {
      parse_asm_label(p, var);
      continue;
    } else if (check(p, TK___ATTRIBUTE__)) {
      attribute_list(p, var->ty, false, &attr);
      continue;
    }
    break;
  }
  // Object alignment includes _Alignas and GNU aligned from both positions.
  if (var->kind != OBJ_FUNCTION && attr.align > var->align)
    var->align = attr.align;
  // Merge prefix and postfix _Noreturn/GNU noreturn into the existing object
  // flag before visibility can return early. GNU noreturn on non-functions is
  // diagnosed and ignored rather than changing the type.
  if (var->kind == OBJ_FUNCTION) {
    if (attr.noreturn_tok || attr.gnu_noreturn_tok)
      var->is_noreturn = true;
    var->inline_policy = merge_inline_policy(
        p, var->inline_policy, attr.inline_policy, attr.inline_tok);
  } else {
    warn_ignored_noreturn(p, attr.gnu_noreturn_tok);
    if (attr.inline_policy != INLINE_DEFAULT)
      warn_ignored_inline(p, attr.inline_policy, attr.inline_tok);
  }
  if (attr.visibility == VISIBILITY_UNSPECIFIED)
    return;
  if (var->visibility == VISIBILITY_UNSPECIFIED) {
    var->visibility = attr.visibility;
    return;
  }
  if (var->visibility != attr.visibility)
    error_tok(attr.visibility_tok, "conflicting visibility for %s", var->name);
}

// C11 6.7.1: _Thread_local declares objects with thread storage duration.
// It may not declare functions, and block-scope objects also need static or
// extern rather than automatic storage duration.
static void check_tls_decl(Token *tok, Type *ty, VarAttr *attr,
                           bool is_global) {
  if (!attr || !attr->is_tls)
    return;
  if (ty->kind == TY_FUNC)
    error_tok(tok, "_Thread_local may not be used on a function");
  if (!is_global && !attr->is_static && !attr->is_extern)
    error_tok(tok, "_Thread_local at block scope requires static or extern");
}

// declaration = declspec (declarator ("=" expr)? ("," declarator ("="
// declaration = declspec declarator ("," declarator)* ";"
// When is_global is true, object declarators produce global variables.
// When false (inside a function body), they produce locals/VLAs/static-locals.
static Stmt *declaration(Parser *p, Type *basety, VarAttr *attr,
                         bool is_global) {
  Stmt head = {};
  Stmt *cur = &head;
  bool first = true;

  while (!check(p, TK_SEMICOLON)) {
    if (!first)
      expect(p, TK_COMMA);
    first = false;

    Declarator decl = declarator(p, basety);
    Type *ty = decl.ty;
    if (!decl.name)
      error_tok(decl.name_pos, "name omitted");
    check_tls_decl(decl.name, ty, attr, is_global);

    if (ty->kind == TY_FUNC) {
      if (!is_global && attr && attr->is_static)
        error_tok(decl.name,
                  "static function declaration is not allowed in block scope");
      if (!parse_func_decl(p, attr, &decl, is_global)) {
        // Function definition — body already consumed, no trailing ';'.
        if (!is_global)
          error_tok(peek(p),
                    "function definition is not allowed in this context");
        BlockStmt *node = new_block_stmt(peek(p));
        node->body = head.next;
        return &node->base;
      }
      continue;
    }
    // variables
    if (attr)
      reject_noreturn(attr->noreturn_tok);
    if (type_kind(ty) == TY_VOID)
      error_tok(peek(p), "variable declared void");

    if (attr && attr->is_inline)
      error_tok(peek(p), "'inline' can only appear on functions");

    if (ty->kind == TY_VLA &&
        (is_global || (attr && (attr->is_static || attr->is_extern))))
      error_tok(decl.name,
                "variable-sized object may not have static storage duration");

    if (is_global || (attr && attr->is_extern)) {
      parse_gvar_decl(p, attr, &decl, is_global);
      continue;
    }

    if (is_incomplete_enum_type(ty))
      error_tok(decl.name, "variable has incomplete type");

    if (attr && attr->is_static) {
      // static local variable
      // it will modify the name to anonymous name, that's differet from
      // parse_gvar_decl so we should not put this logic into parse_gvar_decl
      char *name = get_ident(decl.name);
      Obj *var = new_anon_gvar(p, ty);
      // Local static TLS still needs an anonymous thread-local global.
      var->is_tls = attr->is_tls;
      after_declaration(p, var, attr);
      bind_var(p, decl.name, name, var);
      if (consume(p, TK_ASSIGN))
        gvar_initializer(p, var);
      continue;
    }

    // Generate code for computing a VLA size. Needed even when ty
    // is not VLA because it may be a pointer to VLA
    // (e.g. int (*foo)[n][m] where n and m are variables.)
    Expr *seq = new_seq(peek(p));
    compute_vla_size(p, seq, ty, peek(p));
    sema_expr(seq);
    cur = cur->next = make_expr_stmt(seq, peek(p));

    if (ty->kind == TY_VLA) {
      if (check(p, TK_ASSIGN))
        error_tok(peek(p), "variable-sized object may not be initialized");

      Obj *var = new_lvar(p, decl.name, ty);
      after_declaration(p, var, attr);
      VlaScope *vla = NULL;
      if (p->fn) {
        vla = calloc(1, sizeof(VlaScope));
        vla->parent = p->fn->vla_head;
        p->fn->vla_head = vla;
      }
      Token *name_tok = decl.name;
      Expr *expr = new_binary(
          BO_ASSIGN, new_vla_ptr(var, name_tok),
          new_alloca(new_var_node(ty->vla.size, name_tok), vla), name_tok);
      cur = cur->next = make_expr_stmt(expr, name_tok);
      continue;
    }

    Obj *var = new_lvar(p, decl.name, ty);
    after_declaration(p, var, attr);

    if (consume(p, TK_ASSIGN)) {
      Expr *expr = lvar_initializer(p, var);
      cur = cur->next = make_expr_stmt(expr, peek(p));
    }

    if (type_size(var->ty) < 0)
      error_tok(decl.name, "variable has incomplete type");
    if (type_kind(var->ty) == TY_VOID)
      error_tok(decl.name, "variable declared void");
  }

  BlockStmt *node = new_block_stmt(peek(p));
  node->body = head.next;
  expect(p, TK_SEMICOLON);
  return &node->base;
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

  Member *mem = get_struct_member(ty, tok);
  if (!mem)
    error_tok(tok, "struct has no such member");

  // An anonymous member leaves the same designator for its child.
  if (mem->name)
    advance(p);
  else
    p->tok = start;
  return mem;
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
    // Discard the previous member's fields in case it is selected again.
    if (init->mem && init->mem != mem)
      init->children[init->mem->idx] = new_initializer(init->mem->ty, false);
    init->expr = NULL;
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

// Unnamed bit-fields affect layout but consume no initializer.
static Member *skip_unnamed_bitfields(Member *mem) {
  while (mem && mem->is_bitfield && !mem->name)
    mem = mem->next;
  return mem;
}

// struct-initializer1 = "{" initializer ("," initializer)* ","? "}"
static void struct_initializer1(Parser *p, Initializer *init) {
  expect(p, TK_LBRACE);

  Member *mem = skip_unnamed_bitfields(init->ty->record->members);
  bool first = true;

  while (!consume_end(p)) {
    if (!first)
      expect(p, TK_COMMA);
    first = false;

    if (check(p, TK_DOT)) {
      mem = struct_designator(p, init->ty);
      designation(p, init->children[mem->idx]);
      mem = skip_unnamed_bitfields(mem->next);
      continue;
    }

    if (mem) {
      initializer2(p, init->children[mem->idx]);
      mem = skip_unnamed_bitfields(mem->next);
    } else {
      skip_excess_element(p);
    }
  }
}

// struct-initializer2 = initializer ("," initializer)*
static void struct_initializer2(Parser *p, Initializer *init, Member *mem) {
  bool first = true;

  for (mem = skip_unnamed_bitfields(mem); mem && !is_end(p);
       mem = skip_unnamed_bitfields(mem->next)) {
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
  // Several designators can initialize fields of the same union member.
  if (check(p, TK_LBRACE) && lookahead(p, 1)->kind == TK_DOT) {
    advance(p);
    for (;;) {
      if (!check(p, TK_DOT))
        error_tok(peek(p), "expected a field designator");
      designation(p, init);
      if (consume_end(p))
        return;
      expect(p, TK_COMMA);
    }
  }

  init->mem = skip_unnamed_bitfields(init->ty->record->members);

  if (consume(p, TK_LBRACE)) {
    if (init->mem)
      initializer2(p, init->children[init->mem->idx]);
    consume(p, TK_COMMA);
    expect(p, TK_RBRACE);
  } else if (init->mem) {
    initializer2(p, init->children[init->mem->idx]);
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
    Expr *expr = sema_value(assign(p));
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

// Only the initializer needs a layout with a concrete trailing array.
static Type *flexible_storage_type(Type *ty, Type *tail_ty, Token *tok) {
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

  cur->ty = tail_ty;
  int64_t size =
      MAX((int64_t)record->size, (int64_t)cur->offset + type_size(tail_ty));
  record->size = checked_size(size, tok, "type");
  record->members = head.next;
  ty->record = record;
  return ty;
}

static Initializer *initializer(Parser *p, Obj *var) {
  Type *ty = var->ty;
  Token *start = peek(p);
  Initializer *init = new_initializer(ty, true);

  if (ty->kind == TY_ARRAY && is_char_type(ty->array.elem) &&
      check(p, TK_LBRACE) && lookahead(p, 1)->kind == TK_STR) {
    // special string initializer: char v[] = { "str" }; -> char v[] = "str";
    advance(p);
    string_initializer(p, init);
    consume_end(p);
  } else if (is_agg_type(ty) && !check(p, TK_LBRACE))
    init->expr = sema_assign_convert(ty, assign(p));
  else
    initializer2(p, init);

  // Complete ordinary arrays, but keep a flexible object's declared type.
  var->ty = init->ty;
  if (!is_agg_type(ty) || !ty->record->is_flexible)
    return init;

  Member *mem = ty->record->members;
  while (mem->next)
    mem = mem->next;
  Type *tail_ty = init->children[mem->idx]->ty;
  if (type_size(tail_ty) == 0)
    return init;
  if (var->is_compound_literal)
    error_tok(start,
              "initialization of flexible array member in a compound literal");
  if (var->kind == OBJ_LOCAL)
    error_tok(start, "non-static initialization of a flexible array member");
  init->ty = flexible_storage_type(ty, tail_ty, start);
  return init;
}

static Expr *init_desg_expr(InitDesg *desg, Token *tok) {
  if (desg->var)
    return new_var_node(desg->var, tok);

  if (desg->member)
    return new_member_node(init_desg_expr(desg->next, tok), desg->member, tok);

  Expr *lhs = init_desg_expr(desg->next, tok);
  Expr *rhs = new_num(desg->idx, tok);
  return new_unary(UO_DEREF, new_binary(BO_ADD, lhs, rhs, tok), tok);
}

static void create_lvar_init(Expr *seq, Initializer *init, Type *ty,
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

  Expr *lhs = init_desg_expr(desg, tok);
  Expr *assign_expr = new_binary_node(BO_ASSIGN, lhs, init->expr, tok);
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
static Expr *lvar_initializer(Parser *p, Obj *var) {
  Token *tok = peek(p);
  Initializer *init = initializer(p, var);
  InitDesg desg = {NULL, 0, NULL, var};
  Expr *lhs = NULL;
  if (var->ty->kind == TY_ARRAY || var->ty->kind == TY_VLA ||
      is_agg_type(var->ty)) {
    // If a partial initializer list is given, the standard requires
    // that unspecified elements are set to 0. Here, we simply
    // zero-initialize the entire memory region of a variable before
    // initializing it with user-supplied values.
    MemzeroExpr *memzero = new_memzero_expr(tok);
    memzero->var = var;
    sema_expr(&memzero->base);
    lhs = &memzero->base;
  }
  Expr *seq = new_seq(tok);
  if (lhs) {
    seq_add_node(seq, lhs);
  }
  create_lvar_init(seq, init, var->ty, &desg, tok);
  sema_expr(seq);
  return seq;
}

// Keep the original expressions and cache static values before code generation.
static void gvar_initializer(Parser *p, Obj *var) {
  Initializer *init = initializer(p, var);
  sema_static_initializer(init);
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
static Stmt *asm_stmt(Parser *p) {
  Token *tok = peek(p);
  AsmStmt *node = new_asm_stmt(tok);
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
  return &node->base;
}

static void enter_control(Parser *p, ControlContext *ctx, Stmt *node) {
  ctx->prev = p->fn->control;
  ctx->node = node;
  ctx->vla = p->fn->vla_head;
  p->fn->control = ctx;
}

static void leave_control(Parser *p, ControlContext *ctx) {
  p->fn->control = ctx->prev;
}

static ControlContext *find_break_context(FunctionContext *fn) {
  return fn->control;
}

// Skip switches to find the nearest enclosing loop.
static ControlContext *find_continue_context(FunctionContext *fn) {
  for (ControlContext *ctx = fn->control; ctx; ctx = ctx->prev)
    if (ctx->node->kind == ND_FOR || ctx->node->kind == ND_DO)
      return ctx;
  return NULL;
}

// Skip loops to find the nearest enclosing switch.
static SwitchStmt *find_switch(FunctionContext *fn) {
  for (ControlContext *ctx = fn->control; ctx; ctx = ctx->prev)
    if (ctx->node->kind == ND_SWITCH)
      return as_switch_stmt(ctx->node);
  return NULL;
}

static char *stmt_break_label(Stmt *node) {
  switch (node->kind) {
  case ND_FOR:
    return as_for_stmt(node)->break_label;
  case ND_DO:
    return as_do_stmt(node)->break_label;
  case ND_SWITCH:
    return as_switch_stmt(node)->break_label;
  default:
    return NULL;
  }
}

static char *stmt_cont_label(Stmt *node) {
  switch (node->kind) {
  case ND_FOR:
    return as_for_stmt(node)->cont_label;
  case ND_DO:
    return as_do_stmt(node)->cont_label;
  default:
    return NULL;
  }
}

// Read the current identifier and record a pending label reference.
static char *parse_label_ref(Parser *p, char **unique_label,
                             GotoStmt *goto_stmt) {
  Token *label_tok = peek(p);
  char *label = get_ident(label_tok);
  advance(p);
  PendingGoto goto_ref = {
      .label = label,
      .tok = label_tok,
      .unique_label = unique_label,
      .goto_stmt = goto_stmt,
  };
  pending_goto_array_push(&p->fn->gotos, goto_ref);
  return label;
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
static Stmt *stmt(Parser *p) {
  Token *tok = peek(p);
  if (tok->kind == TK_RETURN) {
    ReturnStmt *node = new_return_stmt(tok);
    advance(p);
    if (p->fn->obj->is_noreturn)
      warn_tok(tok, "function declared 'noreturn' should not return");
    Type *ty = p->fn->obj->ty->func.ret;
    if (consume(p, TK_SEMICOLON)) {
      if (type_kind(ty) != TY_VOID)
        error_tok(tok, "return with no value in non-void function");
      return &node->base;
    }

    Expr *exp = expr(p);
    expect(p, TK_SEMICOLON);
    exp = sema_value(exp);
    if (type_kind(ty) == TY_VOID) {
      // sema_value already unqualified the value; an atomic type is non-void.
      if (exp->ty->kind != TY_VOID)
        error_tok(tok, "return with a value in void function");
    } else {
      exp = sema_assign_convert(ty, exp);
    }
    node->expr = exp;
    return &node->base;
  }

  if (tok->kind == TK_IF) {
    IfStmt *node = new_if_stmt(tok);
    advance(p);
    expect(p, TK_LPAREN);
    node->cond = expr(p);
    expect(p, TK_RPAREN);
    node->then = stmt(p);
    if (consume(p, TK_ELSE))
      node->_else = stmt(p);
    sema_stmt(&node->base);
    return &node->base;
  }

  if (tok->kind == TK_SWITCH) {
    SwitchStmt *node = new_switch_stmt(tok);
    advance(p);
    expect(p, TK_LPAREN);
    node->cond = expr(p);
    expect(p, TK_RPAREN);

    node->break_label = new_unique_name(p);
    node->vla_chain = p->fn->vla_head;
    ControlContext ctx = {};
    enter_control(p, &ctx, &node->base);
    node->then = stmt(p);
    leave_control(p, &ctx);
    sema_stmt(&node->base);
    return &node->base;
  }

  if (tok->kind == TK_CASE) {
    SwitchStmt *sw = find_switch(p->fn);
    if (!sw)
      error_tok(tok, "stray case");

    CaseStmt *node = new_case_stmt(tok);
    advance(p);
    uint64_t begin = (uint64_t)const_expr(p);
    uint64_t end;

    if (consume(p, TK_ELLIPSIS)) {
      // [GNU] Case ranges, e.g. "case 1 ... 5:"
      end = (uint64_t)const_expr(p);
    } else {
      end = begin;
    }

    expect(p, TK_COLON);
    node->label = new_unique_name(p);
    if (!vla_jump_legal(p->fn->vla_head, sw->vla_chain, NULL))
      error_tok(tok,
                "switch jumps into scope of identifier with variably modified "
                "type");
    node->begin = begin;
    node->end = end;
    // Prepend before parsing the body so case labels remain in reverse source
    // order, including stacked labels.
    node->case_next = sw->case_next;
    sw->case_next = node;
    node->stmt = stmt(p);
    return &node->base;
  }

  if (tok->kind == TK_DEFAULT) {
    SwitchStmt *sw = find_switch(p->fn);
    if (!sw)
      error_tok(tok, "stray default");
    if (sw->default_case)
      error_tok(tok, "multiple default labels in one switch");

    CaseStmt *node = new_case_stmt(tok);
    advance(p);
    expect(p, TK_COLON);
    node->label = new_unique_name(p);
    if (!vla_jump_legal(p->fn->vla_head, sw->vla_chain, NULL))
      error_tok(tok,
                "switch jumps into scope of identifier with variably modified "
                "type");
    // Register before parsing the body so stacked default labels are rejected.
    sw->default_case = node;
    node->stmt = stmt(p);
    return &node->base;
  }

  if (tok->kind == TK_FOR) {
    ForStmt *node = new_for_stmt(tok);
    advance(p);
    expect(p, TK_LPAREN);

    enter_scope(p);

    node->break_label = new_unique_name(p);
    node->cont_label = new_unique_name(p);
    ControlContext ctx = {};
    enter_control(p, &ctx, &node->base);

    if (is_typename(p, peek(p))) {
      Type *basety = declspec(p, NULL);
      node->init = declaration(p, basety, NULL, false);
    } else {
      node->init = expr_stmt(p);
    }
    // Break and continue both keep for-init VLAs; the merge block restores
    // them on normal exit.
    ctx.vla = p->fn->vla_head;

    if (!check(p, TK_SEMICOLON))
      node->cond = expr(p);
    expect(p, TK_SEMICOLON);

    if (!check(p, TK_RPAREN))
      node->inc = expr(p);
    expect(p, TK_RPAREN);

    node->then = stmt(p);

    node->vla_restore = scope_vla_restore(p);
    leave_scope(p);
    leave_control(p, &ctx);
    sema_stmt(&node->base);
    return &node->base;
  }

  if (tok->kind == TK_WHILE) {
    ForStmt *node = new_for_stmt(tok);
    advance(p);
    expect(p, TK_LPAREN);
    node->cond = expr(p);
    expect(p, TK_RPAREN);

    node->break_label = new_unique_name(p);
    node->cont_label = new_unique_name(p);
    ControlContext ctx = {};
    enter_control(p, &ctx, &node->base);

    node->then = stmt(p);

    leave_control(p, &ctx);
    sema_stmt(&node->base);
    return &node->base;
  }

  if (tok->kind == TK_DO) {
    DoStmt *node = new_do_stmt(tok);

    node->break_label = new_unique_name(p);
    node->cont_label = new_unique_name(p);
    ControlContext ctx = {};
    enter_control(p, &ctx, &node->base);

    advance(p);
    node->then = stmt(p);

    // Leave before parsing the trailing condition.
    leave_control(p, &ctx);

    expect(p, TK_WHILE);
    expect(p, TK_LPAREN);
    node->cond = expr(p);
    expect(p, TK_RPAREN);
    expect(p, TK_SEMICOLON);
    sema_stmt(&node->base);
    return &node->base;
  }

  if (tok->kind == TK_ASM)
    return asm_stmt(p);

  if (tok->kind == TK_GOTO) {
    advance(p);
    if (check(p, TK_STAR)) {
      // [GNU] `goto *ptr` jumps to the address specified by `ptr`.
      GotoExprStmt *node = new_goto_expr_stmt(tok);
      if (p->fn && p->fn->obj->fn)
        p->fn->obj->fn->disable_vla_restore = true;
      advance(p);
      node->expr = expr(p);
      expect(p, TK_SEMICOLON);
      sema_stmt(&node->base);
      return &node->base;
    }

    GotoStmt *node = new_goto_stmt(tok);
    node->vla_chain = p->fn->vla_head;
    node->label = parse_label_ref(p, &node->unique_label, node);
    expect(p, TK_SEMICOLON);
    return &node->base;
  }

  if (tok->kind == TK_BREAK) {
    ControlContext *ctx = find_break_context(p->fn);
    if (!ctx)
      error_tok(tok, "stray break");
    GotoStmt *node = new_goto_stmt(tok);
    node->unique_label = stmt_break_label(ctx->node);
    node->vla_chain = p->fn->vla_head;
    node->vla_restore = vla_oldest_exited(node->vla_chain, ctx->vla);
    advance(p);
    expect(p, TK_SEMICOLON);
    return &node->base;
  }

  if (tok->kind == TK_CONTINUE) {
    ControlContext *ctx = find_continue_context(p->fn);
    if (!ctx)
      error_tok(tok, "stray continue");
    GotoStmt *node = new_goto_stmt(tok);
    node->unique_label = stmt_cont_label(ctx->node);
    node->vla_chain = p->fn->vla_head;
    node->vla_restore = vla_oldest_exited(node->vla_chain, ctx->vla);
    advance(p);
    expect(p, TK_SEMICOLON);
    return &node->base;
  }

  if (tok->kind == TK_IDENT && lookahead(p, 1)->kind == TK_COLON) {
    LabelStmt *node = new_label_stmt(tok);
    node->label = strndup(tok->loc, tok->len);
    node->unique_label = new_unique_name(p);
    node->vla_chain = p->fn->vla_head;
    advance(p);
    advance(p);
    node->stmt = stmt(p);
    node->goto_next = p->fn->labels;
    p->fn->labels = node;
    return &node->base;
  }

  if (tok->kind == TK_LBRACE) {
    advance(p);
    return compound_stmt(p);
  }

  return expr_stmt(p);
}

// Parse a compound statement in the current scope.
static Stmt *compound_stmt_body(Parser *p) {
  BlockStmt *node = new_block_stmt(peek(p));
  Stmt head = {};
  Stmt *cur = &head;

  while (!check(p, TK_RBRACE)) {
    if (check(p, TK_STATIC_ASSERT)) {
      static_assert_decl(p);
      continue;
    }

    if (is_typename(p, peek(p)) && lookahead(p, 1)->kind != TK_COLON) {
      VarAttr attr = {};
      Type *basety = declspec(p, &attr);

      if (attr.is_typedef) {
        parse_typedef(p, basety, &attr);
        continue;
      }

      cur = cur->next = declaration(p, basety, &attr, false);
    } else {
      cur = cur->next = stmt(p);
    }
  }

  node->body = head.next;
  expect(p, TK_RBRACE);
  return &node->base;
}

// compound-stmt = (typedef | declaration | stmt)* "}"
static Stmt *compound_stmt(Parser *p) {
  enter_scope(p);
  Stmt *node = compound_stmt_body(p);
  as_block_stmt(node)->vla_restore = scope_vla_restore(p);
  leave_scope(p);
  return node;
}

// expr-stmt = expr? ";"
static Stmt *expr_stmt(Parser *p) {
  if (check(p, TK_SEMICOLON)) {
    Token *tok = advance(p);
    BlockStmt *node = new_block_stmt(tok);
    return &node->base;
  }

  Token *tok = peek(p);
  if (tok->kind == TK_STATIC_ASSERT)
    error_tok(tok, "_Static_assert is not allowed as a statement");
  ExprStmt *node = new_expr_stmt(tok);
  node->expr = expr(p);
  sema_stmt(&node->base);
  expect(p, TK_SEMICOLON);
  return &node->base;
}

// expr = parse_expr(BP_COMMA)
static Expr *expr(Parser *p) { return parse_expr(p, BP_COMMA); }

static int64_t const_expr(Parser *p) {
  Expr *node = conditional(p);
  int64_t val;
  EvalFailure failure = {};
  if (eval_ice(node, &val, &failure) != EVAL_OK)
    eval_error_reason(failure.node ? failure.node : node, failure.reason);
  return val;
}

static void static_assert_fail(Token *start, Token *msg) {
  // Only the decoded literal contains all adjacent strings.
  Type *ty = msg->literal->ty;
  int len = ty->array.len - 1;
  int size = type_size(ty->array.elem);
  char *buf = calloc(ty->array.len, 4);
  char *out = buf;
  unsigned char *str = (unsigned char *)msg->literal->str;

  for (int i = 0; i < len; i++) {
    uint32_t cp;
    if (size == 1) {
      cp = str[i];
    } else if (size == 2) {
      uint16_t u;
      memcpy(&u, str + i * 2, 2);
      cp = u;
      if (u >= 0xd800 && u <= 0xdbff && i + 1 < len) {
        uint16_t lo;
        memcpy(&lo, str + (i + 1) * 2, 2);
        if (lo >= 0xdc00 && lo <= 0xdfff) {
          cp = 0x10000 + ((u - 0xd800) << 10) + (lo - 0xdc00);
          i++;
        }
      }
    } else {
      uint32_t u;
      memcpy(&u, str + i * 4, 4);
      cp = u;
    }
    if (cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff))
      cp = 0xfffd;
    if (!cp) {
      *out++ = '\\';
      *out++ = '0';
    } else if (size == 1) {
      *out++ = (char)cp;
    } else {
      out += utf8_encode(out, cp);
    }
  }
  *out = '\0';
  error_tok(start, "static assertion failed: %s", buf);
}

// static-assert-declaration = "_Static_assert" "(" const-expr "," str ")" ";"
static void static_assert_decl(Parser *p) {
  Token *start = expect(p, TK_STATIC_ASSERT);
  expect(p, TK_LPAREN);
  int64_t val = const_expr(p);
  expect(p, TK_COMMA);
  Token *msg = peek(p);
  if (msg->kind != TK_STR)
    error_tok(msg, "expected string literal");
  advance(p);
  expect(p, TK_RPAREN);
  expect(p, TK_SEMICOLON);

  if (val != 0)
    return;

  static_assert_fail(start, msg);
}

// assign = parse_expr(BP_ASSIGN)
static Expr *assign(Parser *p) { return parse_expr(p, BP_ASSIGN); }

// conditional = parse_expr(BP_CONDITIONAL)
static Expr *conditional(Parser *p) { return parse_expr(p, BP_CONDITIONAL); }

// Parse `? expr : conditional` after `?` has been consumed.
static Expr *parse_conditional_rhs(Parser *p, Expr *cond, Token *tok,
                                   int min_bp) {
  CondExpr *node = new_cond_expr(tok);
  node->cond = cond;
  // GNU a ?: b leaves then NULL instead of synthesizing a temporary.
  if (!consume(p, TK_COLON)) {
    node->then = expr(p);
    expect(p, TK_COLON);
  }
  node->_else = parse_expr(p, min_bp);
  sema_expr(&node->base);
  return &node->base;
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

static Expr *parse_tail(Parser *p, Expr *lhs, int min_bp) {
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

static Expr *parse_expr(Parser *p, int min_bp) {
  return parse_tail(p, parse_prefix(p, true), min_bp);
}

// A unary-expression cannot start with a cast. sizeof, _Alignof, ++ and --
// take unary-expression operands, while casts and other unary operators
// take cast-expression operands.
static Expr *parse_unary(Parser *p) {
  return parse_tail(p, parse_prefix(p, false), BP_PREFIX);
}

static Expr *parse_infix(Parser *p, Expr *lhs, Token *tok, int min_bp) {
  if (tok->kind == TK_QUESTION)
    return parse_conditional_rhs(p, lhs, tok, min_bp);

  Expr *rhs = parse_expr(p, min_bp);

  switch (tok->kind) {
  case TK_COMMA:
    return new_binary(BO_COMMA, lhs, rhs, tok);
  case TK_ASSIGN:
    return new_binary(BO_ASSIGN, lhs, rhs, tok);
  case TK_PLUS_ASSIGN:
    return new_binary(BO_ADD_ASSIGN, lhs, rhs, tok);
  case TK_MINUS_ASSIGN:
    return new_binary(BO_SUB_ASSIGN, lhs, rhs, tok);
  case TK_MUL_ASSIGN:
    return new_binary(BO_MUL_ASSIGN, lhs, rhs, tok);
  case TK_SLASH_ASSIGN:
    return new_binary(BO_DIV_ASSIGN, lhs, rhs, tok);
  case TK_PERCENT_ASSIGN:
    return new_binary(BO_MOD_ASSIGN, lhs, rhs, tok);
  case TK_AMP_ASSIGN:
    return new_binary(BO_BITAND_ASSIGN, lhs, rhs, tok);
  case TK_PIPE_ASSIGN:
    return new_binary(BO_BITOR_ASSIGN, lhs, rhs, tok);
  case TK_CARET_ASSIGN:
    return new_binary(BO_BITXOR_ASSIGN, lhs, rhs, tok);
  case TK_SHL_ASSIGN:
    return new_binary(BO_SHL_ASSIGN, lhs, rhs, tok);
  case TK_SHR_ASSIGN:
    return new_binary(BO_SHR_ASSIGN, lhs, rhs, tok);
  case TK_PLUS:
    return new_binary(BO_ADD, lhs, rhs, tok);
  case TK_MINUS:
    return new_binary(BO_SUB, lhs, rhs, tok);
  case TK_STAR:
    return new_binary(BO_MUL, lhs, rhs, tok);
  case TK_SLASH:
    return new_binary(BO_DIV, lhs, rhs, tok);
  case TK_PERCENT:
    return new_binary(BO_MOD, lhs, rhs, tok);
  case TK_SHL:
    return new_binary(BO_SHL, lhs, rhs, tok);
  case TK_SHR:
    return new_binary(BO_SHR, lhs, rhs, tok);
  case TK_LT:
    return new_binary(BO_LT, lhs, rhs, tok);
  case TK_LE:
    return new_binary(BO_LE, lhs, rhs, tok);
  case TK_GT:
    return new_binary(BO_LT, rhs, lhs, tok);
  case TK_GE:
    return new_binary(BO_LE, rhs, lhs, tok);
  case TK_EQ:
    return new_binary(BO_EQ, lhs, rhs, tok);
  case TK_NE:
    return new_binary(BO_NE, lhs, rhs, tok);
  case TK_AMP:
    return new_binary(BO_BITAND, lhs, rhs, tok);
  case TK_CARET:
    return new_binary(BO_BITXOR, lhs, rhs, tok);
  case TK_PIPE:
    return new_binary(BO_BITOR, lhs, rhs, tok);
  case TK_LOGAND:
    return new_binary(BO_LOGAND, lhs, rhs, tok);
  case TK_LOGOR:
    return new_binary(BO_LOGOR, lhs, rhs, tok);
  default:
    error_tok(tok, "invalid expression");
  }
}

// The type-name has already been parsed and the cursor is at "{".
static Expr *parse_compound_literal(Parser *p, Type *ty, Token *start) {
  Token *init_tok = peek(p);
  if (p->scope->next == NULL) {
    // global scope
    Obj *var = new_anon_gvar(p, ty);
    // global compound literal reference this anonymous var
    var->is_live = true;
    var->is_compound_literal = true;
    gvar_initializer(p, var);
    return new_var_node(var, start);
  }

  Obj *var = new_lvar(p, NULL, ty);
  var->is_compound_literal = true;
  Expr *lhs = lvar_initializer(p, var);
  Expr *rhs = new_var_node(var, init_tok);
  // Keep the original type so outer contexts such as sizeof/_Alignof
  // can decide whether to decay it. Keep using comma, not seq format.
  Expr *node = new_binary_node(BO_COMMA, lhs, rhs, start);
  sema_comma_preserve(node);
  return node;
}

// Flexible array members share the internal zero-length array representation,
// so distinguish them from explicit [0] when sizeof is applied directly.
static bool is_flexible_member_ref(Expr *node) {
  if (!node || node->kind != ND_MEMBER)
    return false;
  MemberExpr *member = as_member_expr(node);
  if (!member->member || member->member->next)
    return false;
  if (!member->lhs || !member->lhs->ty ||
      type_kind(member->lhs->ty) != TY_STRUCT)
    return false;
  return member->lhs->ty->record->is_flexible &&
         type_kind(member->member->ty) == TY_ARRAY;
}

static Expr *size_or_align_of_node(Expr *node, bool is_sizeof, Token *tok) {
  if (node->kind == ND_MEMBER) {
    Member *mem = as_member_expr(node)->member;
    if (mem && mem->is_bitfield)
      error_tok(tok, is_sizeof
                         ? "invalid application of 'sizeof' to bit-field"
                         : "invalid application of '_Alignof' to bit-field");
  }
  if (is_sizeof && is_flexible_member_ref(node))
    error_tok(tok, "invalid application of 'sizeof' to flexible array "
                   "member of incomplete type");
  check_size_align_type(tok, node->ty, is_sizeof);
  if (is_sizeof) {
    if (node->ty->kind == TY_VLA)
      return new_var_node(node->ty->vla.size, tok);
    return new_ulong(type_size(node->ty), tok);
  }
  if (node->kind == ND_VAR) {
    Obj *var = as_var_expr(node)->var;
    int align = type_align(node->ty);
    if (var->align > align)
      align = var->align;
    return new_ulong(align, tok);
  }
  if (node->kind == ND_MEMBER) {
    Member *mem = as_member_expr(node)->member;
    if (mem && mem->align > 0)
      return new_ulong(mem->align, tok);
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
static Expr *parse_prefix(Parser *p, bool allow_cast) {
  Token *tok = peek(p);
  if (check(p, TK_LPAREN) && is_typename(p, lookahead(p, 1))) {
    Token *start = advance(p);
    Type *ty = typename(p);
    expect(p, TK_RPAREN);
    if (is_incomplete_enum_type(ty))
      error_tok(start, "incomplete enum type");

    // Parse a compound literal here so the type is parsed only once and
    // postfix operators bind to it in the Pratt loop.
    if (check(p, TK_LBRACE))
      return parse_compound_literal(p, ty, start);

    if (!allow_cast)
      error_tok(start, "expected expression");

    // type cast
    Expr *node = new_explicit_cast(parse_expr(p, BP_PREFIX), ty);
    node->tok = start;
    Type *base = type_base(ty);
    if (is_pointer_type(ty) && base && base->kind == TY_VLA &&
        !base->vla.size) {
      Expr *seq = new_seq(start);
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
    return new_unary(UO_NEG, parse_expr(p, BP_PREFIX), tok);
  }

  if (tok->kind == TK_AMP) {
    advance(p);
    Expr *lhs = parse_expr(p, BP_PREFIX);
    // NO TYPE DECAY
    if (lhs->kind == ND_MEMBER) {
      MemberExpr *member = as_member_expr(lhs);
      if (member->member->is_bitfield)
        error_tok(tok, "cannot take address of bitfield");
    }
    return new_unary(UO_ADDR, lhs, tok);
  }

  if (tok->kind == TK_STAR) {
    advance(p);
    Expr *node = parse_expr(p, BP_PREFIX);
    return new_unary(UO_DEREF, node, tok);
  }

  if (tok->kind == TK_BANG) {
    advance(p);
    return new_unary(UO_NOT, parse_expr(p, BP_PREFIX), tok);
  }

  if (tok->kind == TK_TILDE) {
    advance(p);
    return new_unary(UO_BITNOT, parse_expr(p, BP_PREFIX), tok);
  }

  // Read ++i as i+=1
  if (tok->kind == TK_INC) {
    advance(p);
    return new_binary(BO_ADD_ASSIGN, parse_unary(p), new_num(1, tok), tok);
  }

  // Read --i as i-=1
  if (tok->kind == TK_DEC) {
    advance(p);
    return new_binary(BO_SUB_ASSIGN, parse_unary(p), new_num(1, tok), tok);
  }

  // [GNU] labels-as-values
  if (tok->kind == TK_LOGAND) {
    if (!p->fn)
      error_tok(tok, "label address used outside of a function");
    if (p->fn->obj->fn)
      p->fn->obj->fn->has_label_address = true;
    LabelValExpr *node = new_label_val_expr(tok);
    advance(p);
    node->label = parse_label_ref(p, &node->unique_label, NULL);
    node->parent_fn = p->fn->obj;
    sema_expr(&node->base);
    return &node->base;
  }

  return primary(p);
}

static void check_complete_member(Token *tok, Type *ty) {
  while (type_kind(ty) == TY_ARRAY)
    ty = type_base(ty);
  TypeKind kind = type_kind(ty);
  if (((kind == TY_STRUCT || kind == TY_UNION) &&
       ty->record->state != TAG_COMPLETE) ||
      is_incomplete_enum_type(ty))
    error_tok(tok, "field has incomplete type");
}

static void set_member_align(Member *mem, VarAttr *attr) {
  mem->align = attr->align;
  mem->is_packed = attr->is_packed;
}

static int effective_member_align(Record *record, Member *mem) {
  int base = record->is_packed || mem->is_packed ? 1 : type_align(mem->ty);
  return MAX(mem->align, base);
}

static bool is_zero_width_bitfield(Member *mem) {
  return mem->is_bitfield && mem->bit_width == 0;
}

// struct-members = (declspec declarator (","  declarator)* ";")*
static void struct_members(Parser *p, Type *ty) {
  Member head = {};
  Member *cur = &head;
  int idx = 0;

  while (!check(p, TK_RBRACE)) {
    if (check(p, TK_STATIC_ASSERT)) {
      static_assert_decl(p);
      continue;
    }

    Token *start = peek(p);
    VarAttr attr = {};
    Type *basety = declspec(p, &attr);
    reject_noreturn(attr.noreturn_tok);
    warn_ignored_noreturn(p, attr.gnu_noreturn_tok);
    if (attr.inline_policy != INLINE_DEFAULT)
      warn_ignored_inline(p, attr.inline_policy, attr.inline_tok);
    if (attr.is_tls)
      error_tok(start,
                "_Thread_local is not allowed on a struct or union member");
    bool first = true;

    // Anonymous struct member
    if (is_agg_type(basety) && consume(p, TK_SEMICOLON)) {
      check_complete_member(start, basety);
      Member *mem = calloc(1, sizeof(Member));
      mem->ty = basety;
      mem->idx = idx++;
      set_member_align(mem, &attr);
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
      VarAttr mattr = attr;
      if (check(p, TK___ATTRIBUTE__)) {
        attribute_list(p, mem->ty, false, &mattr);
      }
      mem->name = decl.name;
      mem->idx = idx++;
      set_member_align(mem, &mattr);

      if (consume(p, TK_COLON)) {
        mem->is_bitfield = true;
        Token *width_tok = peek(p);
        int64_t width = const_expr(p);
        if (is_atomic_type(mem->ty) || !is_integer(mem->ty))
          error_tok(mem->name ? mem->name : start,
                    "bit-field has invalid type");
        if (width < 0)
          error_tok(width_tok, "negative width in bit-field");
        if (width == 0 && mem->name)
          error_tok(width_tok, "zero width for bit-field");
        int64_t max_width =
            type_kind(mem->ty) == TY_BOOL ? 1 : (int64_t)type_size(mem->ty) * 8;
        if (width > max_width)
          error_tok(width_tok, "width of bit-field exceeds its type");
        mem->bit_width = (int)width;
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

static void set_visibility(VarAttr *attr, Visibility visibility, Token *tok) {
  if (!attr)
    return;
  if (attr->visibility == VISIBILITY_UNSPECIFIED) {
    attr->visibility = visibility;
    attr->visibility_tok = tok;
  } else if (attr->visibility != visibility) {
    error_tok(tok, "conflicting visibility attributes");
  }
}

// attribute = ("__attribute__" "(" "(" "packed" ")" ")")*
static void attribute_list(Parser *p, Type *ty, bool record_definition,
                           VarAttr *attr) {
  while (consume(p, TK___ATTRIBUTE__)) {
    expect(p, TK_LPAREN);
    expect(p, TK_LPAREN);

    bool first = true;

    while (!consume(p, TK_RPAREN)) {
      if (!first)
        expect(p, TK_COMMA);
      first = false;

      if (consume_text(p, "packed") || consume_text(p, "__packed__")) {
        if (attr)
          attr->is_packed = true;
        else if (record_definition && is_agg_type(ty))
          ty->record->is_packed = true;
        continue;
      }

      if (consume_text(p, "aligned") || consume_text(p, "__aligned__")) {
        // Declarator attributes raise object alignment, not the shared type.
        int align = 16; // Bare aligned: maximum useful x86-64 alignment.
        if (consume(p, TK_LPAREN)) {
          Token *align_tok = peek(p);
          align = check_alignment(const_expr(p), align_tok, false);
          expect(p, TK_RPAREN);
        }
        if (attr) {
          if (attr->align < align)
            attr->align = align;
        } else if (record_definition) {
          type_set_align(ty, align);
        } else {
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

      if (consume_text(p, "warn_unused_result") ||
          consume_text(p, "__warn_unused_result__") ||
          consume_text(p, "unused") || consume_text(p, "__unused__")) {
        continue;
      }

      if (check_text(p, "always_inline") ||
          check_text(p, "__always_inline__")) {
        Token *tok = advance(p);
        set_inline_policy(p, attr, INLINE_ALWAYS, tok);
        continue;
      }

      if (check_text(p, "noreturn") || check_text(p, "__noreturn__")) {
        Token *tok = advance(p);
        if (attr)
          attr->gnu_noreturn_tok = tok;
        else
          warn_ignored_noreturn(p, tok);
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

      if (check_text(p, "noinline") || check_text(p, "__noinline__")) {
        Token *tok = advance(p);
        set_inline_policy(p, attr, INLINE_NEVER, tok);
        continue;
      }

      if (check_text(p, "stdcall") || check_text(p, "__stdcall__")) {
        Token *tok = advance(p);
        // The current target is x86-64, where stdcall has no ABI effect.
        // Trial declarator parses replay tokens, so only warn on the real
        // parse.
        if (!p->trial_depth)
          warn_tok(tok, "'stdcall' attribute ignored on x86-64");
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

      if (consume_text(p, "visibility") || consume_text(p, "__visibility__")) {
        expect(p, TK_LPAREN);
        Token *arg = peek(p);
        if (arg->kind != TK_STR || !is_char_type(arg->literal->ty->array.elem))
          error_tok(arg, "visibility attribute requires a string literal");
        advance(p);
        Visibility visibility;
        if (!strcmp(arg->literal->str, "default"))
          visibility = VISIBILITY_DEFAULT;
        else if (!strcmp(arg->literal->str, "hidden"))
          visibility = VISIBILITY_HIDDEN;
        else
          error_tok(arg, "unsupported visibility value '%s'",
                    arg->literal->str);
        expect(p, TK_RPAREN);
        set_visibility(attr, visibility, arg);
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
    attribute_list(p, ty, true, NULL);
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
      if (existing->record->state != TAG_FORWARD)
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
  ty->record->state = TAG_DEFINING;
  expect(p, TK_LBRACE);

  // Construct a struct object.
  struct_members(p, ty);
  if (check(p, TK___ATTRIBUTE__)) {
    attribute_list(p, ty, true, NULL);
  }

  *defined = true;
  return ty;
}

// struct-decl = struct-union-decl
static Type *struct_decl(Parser *p) {
  Token *tok = peek(p);
  bool defined = false;
  Type *ty = struct_union_decl(p, TY_STRUCT, &defined);
  if (!defined)
    return ty;

  Record *record = ty->record;
  int align = type_align(ty);
  // Assign offsets within the struct to members.
  int64_t bits = 0;

  // Effective alignment is applied after the closing brace so a trailing
  // packed attribute is accounted for.
  for (Member *mem = record->members; mem; mem = mem->next) {
    mem->align = effective_member_align(record, mem);
    int mem_size = type_size(mem->ty);
    if (is_zero_width_bitfield(mem)) {
      // Zero-width anonymous bitfield aligns the next bit position but does
      // not contribute to the record's alignment.
      bits = align_to64(bits, (int64_t)mem_size * 8);
      continue;
    } else if (mem->is_bitfield) {
      int sz = mem_size;
      if (bits / (sz * 8) != (bits + mem->bit_width - 1) / (sz * 8))
        bits = align_to64(bits, (int64_t)sz * 8);

      int offset = checked_size(bits / 8, tok, "type");
      mem->offset = align_down(offset, sz);
      mem->bit_offset = (int)(bits % (sz * 8));
      bits += mem->bit_width;
    } else {
      bits = align_to64(bits, (int64_t)mem->align * 8);
      mem->offset = checked_size(bits / 8, tok, "type");
      bits += (int64_t)mem_size * 8;
    }

    if (align < mem->align)
      align = mem->align;
  }

  record->align = align;
  int64_t size = align_to64(bits, (int64_t)align * 8) / 8;
  record->size = checked_size(size, tok, "type");
  record->state = TAG_COMPLETE;
  return ty;
}

// union-decl = struct-union-decl
static Type *union_decl(Parser *p) {
  Token *tok = peek(p);
  bool defined = false;
  Type *ty = struct_union_decl(p, TY_UNION, &defined);
  if (!defined)
    return ty;

  Record *record = ty->record;
  // If union, we don't have to assign offsets because they
  // are already initialized to zero. We need to compute the
  // alignment and the size though.
  int align = type_align(ty);
  int64_t size = type_size(ty);
  for (Member *mem = record->members; mem; mem = mem->next) {
    if (is_zero_width_bitfield(mem))
      continue;
    mem->align = effective_member_align(record, mem);
    if (align < mem->align)
      align = mem->align;
    int mem_size = type_size(mem->ty);
    if (size < mem_size)
      size = mem_size;
  }
  record->align = align;
  record->size = checked_size(align_to64(size, align), tok, "type");
  record->state = TAG_COMPLETE;
  return ty;
}

// Find a struct member by name.
static Member *get_struct_member(Type *ty, Token *tok) {
  for (Member *mem = ty->record->members; mem; mem = mem->next) {
    // Anonymous struct member
    if (!mem->name) {
      if (is_agg_type(mem->ty) && get_struct_member(mem->ty, tok))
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
static Expr *struct_ref(Expr *node, Token *tok) {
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

// postfix-tail = "[" expr "]"
//              | "(" func-args ")"
//              | "." ident
//              | "->" ident
//              | "++"
//              | "--"
//
// The Pratt loop has already consumed the postfix operator.
static Expr *parse_postfix(Parser *p, Expr *node, Token *tok) {
  switch (tok->kind) {
  case TK_LPAREN:
    return funcall(p, node);
  case TK_LBRACKET: {
    // x[y] is short for *(x+y)
    Expr *idx = expr(p);
    expect(p, TK_RBRACKET);
    return new_unary(UO_DEREF, new_binary(BO_ADD, node, idx, tok), tok);
  }
  case TK_DOT: {
    Token *member = advance(p);
    return struct_ref(node, member);
  }
  case TK_ARROW: {
    // x->y is short for (*x).y
    Token *member = advance(p);
    node = new_unary(UO_DEREF, node, tok);
    return struct_ref(node, member);
  }
  case TK_INC:
    return new_unary(UO_POST_INC, node, tok);
  case TK_DEC:
    return new_unary(UO_POST_DEC, node, tok);
  default:
    error_tok(tok, "invalid postfix operator");
  }
}

// funcall = (assign ("," assign)*)? ")"
static Expr *funcall(Parser *p, Expr *fn) {
  fn = sema_value(fn);

  assert(type_kind(fn->ty) != TY_FUNC);
  if (!is_pointer_type(fn->ty))
    error_tok(fn->tok, "not a function");

  Type *ty = type_base(fn->ty);
  if (type_kind(ty) != TY_FUNC)
    error_tok(fn->tok, "not a function");

  ExprArray args = {};

  while (!check(p, TK_RPAREN)) {
    if (args.len)
      expect(p, TK_COMMA);

    Expr *arg = assign(p);
    arg = sema_value(arg);

    if (args.len >= ty->func.count && ty->func.kind == FUNC_FIXED)
      error_tok(peek(p), "too many arguments");

    if (args.len < ty->func.count) {
      arg = sema_assign_convert(ty->func.params[args.len], arg);
    } else if (arg->ty->kind == TY_FLOAT) {
      // If parameter type is omitted (e.g. in "...", it's va function), float
      // arguments are promoted to double.
      arg = new_cast(arg, ty_double);
    } else if (is_integer(arg->ty)) {
      // promote small type to int in va function
      arg = integer_promotion(arg);
    }

    expr_array_push(&args, arg);
  }

  if (args.len < ty->func.count)
    error_tok(peek(p), "too few arguments");

  Token *rparen = expect(p, TK_RPAREN);

  FuncallExpr *node = new_funcall_expr(rparen);
  node->lhs = fn;
  node->func_ty = ty;
  node->base.ty = ty->func.ret;
  node->args = args;
  sema_expr(&node->base);

  return &node->base;
}

// C11 6.5.1.1p2: association types must be complete object types other than
// variably modified types. type_base walks pointers/arrays so that pointers
// to VLAs (at any depth) and arrays containing VLAs are also rejected.
static void check_generic_assoc_type(Token *tok, Type *ty) {
  for (Type *t = ty; t; t = type_base(t)) {
    if (t->kind == TY_VLA)
      error_tok(tok, "generic association type may not be variably modified");
  }
  TypeKind kind = type_kind(ty);
  if (kind == TY_VOID || kind == TY_FUNC || is_incomplete_type(ty))
    error_tok(tok, "generic association type must be a complete object type");
}

// generic-selection = "(" assign "," generic-assoc ("," generic-assoc)* ")"
//
// generic-assoc = type-name ":" assign
//               | "default" ":" assign
// e.g. _Generic(({char a[2];a;}), char [2]:"char [2]",char *: "char
// *",default:"default" );
static Expr *generic_selection(Parser *p) {
  Token *start = expect(p, TK_LPAREN);

  Expr *ctrl = assign(p);
  ctrl = sema_value(ctrl);

  Type *control_ty = unqualified_type(ctrl->ty);
  TypeArray assoc_types = {};
  Expr *matched = NULL;
  Expr *default_expr = NULL;

  while (!check(p, TK_RPAREN)) {
    expect(p, TK_COMMA);

    Token *assoc_tok = peek(p);
    if (consume(p, TK_DEFAULT)) {
      if (default_expr)
        error_tok(assoc_tok, "duplicate default in generic selection");
      expect(p, TK_COLON);
      default_expr = assign(p);
      continue;
    }

    if (!is_typename(p, assoc_tok))
      error_tok(assoc_tok, "expected type name in generic association");
    Type *assoc_ty = typename(p);
    check_generic_assoc_type(assoc_tok, assoc_ty);
    for (int i = 0; i < assoc_types.len; i++) {
      if (is_compatible(assoc_types.data[i], assoc_ty))
        error_tok(assoc_tok, "duplicate compatible generic association type");
    }
    type_array_push(&assoc_types, assoc_ty);

    expect(p, TK_COLON);
    Expr *node = assign(p);

    // Keep parsing and checking every association after a match.
    if (is_compatible(control_ty, assoc_ty)) {
      if (matched)
        error_tok(assoc_tok,
                  "controlling expression type is compatible with multiple "
                  "generic association types");
      matched = node;
    }
  }

  expect(p, TK_RPAREN);
  Expr *ret = matched ? matched : default_expr;
  if (!ret)
    error_tok(start, "controlling expression type not compatible with"
                     " any generic association type");
  free(assoc_types.data);
  return ret;
}

static Expr *parse_atomic_is_lock_free(Parser *p, Token *tok) {
  advance(p);
  expect(p, TK_LPAREN);
  Expr *arg = assign(p);
  expect(p, TK_RPAREN);
  return sema_atomic_is_lock_free(arg, tok);
}

static Expr *parse_atomic_fetch(Parser *p, Token *tok, BinaryOp op) {
  AtomicFetchExpr *node = new_atomic_fetch_expr(tok);
  node->base.binary_op = op;
  advance(p);
  expect(p, TK_LPAREN);
  node->lhs = assign(p);
  expect(p, TK_COMMA);
  node->rhs = assign(p);
  expect(p, TK_COMMA);
  node->order.expr = assign(p);
  expect(p, TK_RPAREN);
  sema_expr(&node->base);
  return &node->base;
}

static Expr *parse_atomic_load(Parser *p, Token *tok) {
  AtomicLoadExpr *node = new_atomic_load_expr(tok);
  advance(p);
  expect(p, TK_LPAREN);
  node->lhs = assign(p);
  expect(p, TK_COMMA);
  node->order.expr = assign(p);
  expect(p, TK_RPAREN);
  sema_expr(&node->base);
  return &node->base;
}

static Expr *parse_atomic_store(Parser *p, Token *tok) {
  AtomicStoreExpr *node = new_atomic_store_expr(tok);
  advance(p);
  expect(p, TK_LPAREN);
  node->lhs = assign(p);
  expect(p, TK_COMMA);
  node->rhs = assign(p);
  expect(p, TK_COMMA);
  node->order.expr = assign(p);
  expect(p, TK_RPAREN);
  sema_expr(&node->base);
  return &node->base;
}

static Expr *parse_atomic_fence(Parser *p, Token *tok, bool is_signal) {
  AtomicFenceExpr *node = new_atomic_fence_expr(tok);
  node->is_signal = is_signal;
  advance(p);
  expect(p, TK_LPAREN);
  node->order.expr = assign(p);
  expect(p, TK_RPAREN);
  sema_expr(&node->base);
  return &node->base;
}

static Expr *parse_single_builtin_arg(Parser *p) {
  advance(p);
  expect(p, TK_LPAREN);
  if (check(p, TK_RPAREN))
    error_tok(peek(p), "too few arguments");
  Expr *arg = assign(p);
  if (check(p, TK_COMMA))
    error_tok(peek(p), "too many arguments");
  expect(p, TK_RPAREN);
  return arg;
}

// Shared parser for __builtin_clz/__builtin_ctz and their l/ll variants.
// The argument is converted to the selected unsigned width in the call.
static Expr *parse_bit_count(Parser *p, Token *tok, Type *arg_ty,
                             bool trailing) {
  BitCountExpr *node = new_bit_count_expr(tok);
  node->trailing = trailing;
  node->arg = sema_assign_convert(arg_ty, parse_single_builtin_arg(p));
  sema_expr(&node->base);
  return &node->base;
}

static Expr *parse_frame_address(Parser *p, Token *tok) {
  Expr *arg = parse_single_builtin_arg(p);
  int64_t level;
  EvalFailure failure = {};
  if (eval_ice(arg, &level, &failure) != EVAL_OK) {
    if (failure.reason != EVAL_REASON_NONE)
      eval_error_reason(failure.node ? failure.node : arg, failure.reason);
    error_tok(arg->tok, "argument to '__builtin_frame_address' must be an "
                        "integer constant expression");
  }
  if (level != 0)
    error_tok(arg->tok, "argument to '__builtin_frame_address' must be 0");
  FrameAddressExpr *node = new_frame_address_expr(tok);
  sema_expr(&node->base);
  return &node->base;
}

static Expr *parse_atomic_exchange(Parser *p, Token *tok) {
  ExchExpr *node = new_exch_expr(tok);
  advance(p);
  expect(p, TK_LPAREN);
  node->lhs = assign(p);
  expect(p, TK_COMMA);
  node->rhs = assign(p);
  if (consume(p, TK_COMMA))
    node->order.expr = assign(p);
  expect(p, TK_RPAREN);
  sema_expr(&node->base);
  return &node->base;
}

static Expr *parse_atomic_compare_exchange(Parser *p, Token *tok, bool weak,
                                           bool with_orders) {
  CasExpr *node = new_cas_expr(tok);
  node->is_weak = weak;
  advance(p);
  expect(p, TK_LPAREN);
  node->cas_addr = assign(p);
  expect(p, TK_COMMA);
  node->cas_old = assign(p);
  expect(p, TK_COMMA);
  node->cas_new = assign(p);
  if (with_orders) {
    expect(p, TK_COMMA);
    node->order.expr = assign(p);
    expect(p, TK_COMMA);
    node->fail_order.expr = assign(p);
  }
  expect(p, TK_RPAREN);
  sema_expr(&node->base);
  return &node->base;
}

// primary = "(" "{" stmt+ "}" ")"
//         | "(" expr ")"
//         | "sizeof" "(" type-name ")"
//         | "sizeof" unary
//         | "_Alignof" "(" type-name ")"
//         | "_Alignof" unary
//         | "_Generic" generic-selection
//         | "__builtin_types_compatible_p" "(" type-name, type-name ")"
//         | "__builtin_va_arg" "(" assign, type-name ")"
//         | "__builtin_alloca" "(" assign ")"
//         | "__builtin_va_start" "(" assign, assign ")"
//         | "__builtin_va_end" "(" assign ")"
//         | "__builtin_expect" "(" assign, assign ")"
//         | "__builtin_frame_address" "(" assign ")"
//         | "__builtin_(clz|ctz)(l|ll)?(" assign ")"
//         | ident
//         | str
//         | num
static Expr *primary(Parser *p) {
  Token *tok = peek(p);
  Token *start = tok;
  // "(" "{" stmt+ "}" ")"
  if (tok->kind == TK_LPAREN && lookahead(p, 1)->kind == TK_LBRACE) {
    // [GNU] statement expression
    if (!p->fn)
      error_tok(tok, "statement expression used outside of a function");
    StmtExpr *node = new_stmt_expr(tok);
    advance(p);
    advance(p);
    BlockStmt *block = as_block_stmt(compound_stmt(p));
    node->body = block->body;
    node->vla_restore = block->vla_restore;
    sema_expr(&node->base);
    expect(p, TK_RPAREN);
    return &node->base;
  }
  // "(" expr ")"
  if (tok->kind == TK_LPAREN) {
    advance(p);
    Expr *node = expr(p);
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
        if (is_incomplete_enum_type(ty))
          error_tok(tok, "incomplete enum type");
        Expr *node = parse_compound_literal(p, ty, lparen);
        node = parse_tail(p, node, BP_PREFIX);
        return size_or_align_of_node(node, is_sizeof, tok);
      }

      check_size_align_type(tok, ty, is_sizeof);
      if (!is_sizeof)
        return new_ulong(type_align(ty), tok);
      return sizeof_type(p, ty, ty->kind == TY_VLA ? rparen : start);
    }

    Expr *node = parse_unary(p);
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

  if (token_equal(tok, "__builtin_alloca")) {
    AllocaExpr *node = new_alloca_expr(tok);
    if (p->fn && p->fn->obj->fn)
      p->fn->obj->fn->disable_vla_restore = true;
    advance(p);
    expect(p, TK_LPAREN);
    node->lhs = assign(p);
    expect(p, TK_RPAREN);
    sema_expr(&node->base);
    return &node->base;
  }

  if (token_equal(tok, "__builtin_va_arg")) {
    VaArgExpr *node = new_va_arg_expr(tok);
    advance(p);
    expect(p, TK_LPAREN);
    if (check(p, TK_RPAREN))
      error_tok(peek(p), "too few arguments");
    node->lhs = assign(p);
    if (!consume(p, TK_COMMA))
      error_tok(peek(p), "too few arguments");
    if (check(p, TK_RPAREN))
      error_tok(peek(p), "too few arguments");
    node->base.ty = typename(p);
    if (check(p, TK_COMMA))
      error_tok(peek(p), "too many arguments");
    expect(p, TK_RPAREN);
    sema_expr(&node->base);
    return &node->base;
  }

  if (token_equal(tok, "__builtin_va_start")) {
    VaStartExpr *node = new_va_start_expr(tok);
    advance(p);
    expect(p, TK_LPAREN);
    node->lhs = sema_value(assign(p));
    expect(p, TK_COMMA);
    node->rhs = sema_value(assign(p)); // unused in LLVM backend
    expect(p, TK_RPAREN);
    sema_expr(&node->base);
    return &node->base;
  }

  if (token_equal(tok, "__builtin_va_end")) {
    VaEndExpr *node = new_va_end_expr(tok);
    advance(p);
    expect(p, TK_LPAREN);
    node->lhs = sema_value(assign(p));
    expect(p, TK_RPAREN);
    sema_expr(&node->base);
    return &node->base;
  }

  if (token_equal(tok, "__builtin_va_copy")) {
    VaCopyExpr *node = new_va_copy_expr(tok);
    advance(p);
    expect(p, TK_LPAREN);
    node->lhs = sema_value(assign(p));
    expect(p, TK_COMMA);
    node->rhs = sema_value(assign(p));
    expect(p, TK_RPAREN);
    sema_expr(&node->base);
    return &node->base;
  }

  if (token_equal(tok, "__builtin_compare_and_swap"))
    return parse_atomic_compare_exchange(p, tok, false, false);
  if (token_equal(tok, "__builtin_atomic_compare_exchange_weak"))
    return parse_atomic_compare_exchange(p, tok, true, true);
  if (token_equal(tok, "__builtin_atomic_compare_exchange_strong"))
    return parse_atomic_compare_exchange(p, tok, false, true);

  if (token_equal(tok, "__builtin_atomic_thread_fence"))
    return parse_atomic_fence(p, tok, false);
  if (token_equal(tok, "__builtin_atomic_signal_fence"))
    return parse_atomic_fence(p, tok, true);

  if (token_equal(tok, "__builtin_atomic_exchange"))
    return parse_atomic_exchange(p, tok);

  if (token_equal(tok, "__builtin_atomic_is_lock_free"))
    return parse_atomic_is_lock_free(p, tok);

  if (token_equal(tok, "__builtin_atomic_load"))
    return parse_atomic_load(p, tok);
  if (token_equal(tok, "__builtin_atomic_store"))
    return parse_atomic_store(p, tok);

  if (token_equal(tok, "__builtin_atomic_fetch_add"))
    return parse_atomic_fetch(p, tok, BO_ADD);
  if (token_equal(tok, "__builtin_atomic_fetch_sub"))
    return parse_atomic_fetch(p, tok, BO_SUB);
  if (token_equal(tok, "__builtin_atomic_fetch_and"))
    return parse_atomic_fetch(p, tok, BO_BITAND);
  if (token_equal(tok, "__builtin_atomic_fetch_or"))
    return parse_atomic_fetch(p, tok, BO_BITOR);
  if (token_equal(tok, "__builtin_atomic_fetch_xor"))
    return parse_atomic_fetch(p, tok, BO_BITXOR);

  if (token_equal(tok, "__builtin_frame_address"))
    return parse_frame_address(p, tok);

  if (token_equal(tok, "__builtin_expect")) {
    ExpectExpr *node = new_expect_expr(tok);
    advance(p);
    expect(p, TK_LPAREN);
    if (check(p, TK_RPAREN))
      error_tok(peek(p), "too few arguments");
    node->value = assign(p);
    if (!consume(p, TK_COMMA))
      error_tok(peek(p), "too few arguments");
    node->expected = assign(p);
    if (check(p, TK_COMMA))
      error_tok(peek(p), "too many arguments");
    expect(p, TK_RPAREN);
    sema_expr(&node->base);
    return &node->base;
  }

  if (token_equal(tok, "__builtin_clz"))
    return parse_bit_count(p, tok, ty_uint, false);
  if (token_equal(tok, "__builtin_ctz"))
    return parse_bit_count(p, tok, ty_uint, true);
  if (token_equal(tok, "__builtin_clzl"))
    return parse_bit_count(p, tok, ty_ulong, false);
  if (token_equal(tok, "__builtin_ctzl"))
    return parse_bit_count(p, tok, ty_ulong, true);
  if (token_equal(tok, "__builtin_clzll"))
    return parse_bit_count(p, tok, ty_ullong, false);
  if (token_equal(tok, "__builtin_ctzll"))
    return parse_bit_count(p, tok, ty_ullong, true);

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
    if (is_flonum(tok->literal->ty)) {
      FloatExpr *node = new_float_expr(tok);
      node->base.ty = tok->literal->ty;
      node->fval = tok->literal->fval;
      sema_expr(&node->base);
      advance(p);
      return &node->base;
    }
    IntegerExpr *node = new_integer_expr(tok);
    node->base.ty = tok->literal->ty;
    node->val = tok->literal->val;
    sema_expr(&node->base);
    advance(p);
    return &node->base;
  }

  error_tok(tok, "expected a primary expression");
}

static void parse_typedef(Parser *p, Type *basety, VarAttr *attr) {
  bool first = true;

  while (!consume(p, TK_SEMICOLON)) {
    if (!first)
      expect(p, TK_COMMA);
    first = false;

    Declarator decl = declarator(p, basety);
    if (!decl.name)
      error_tok(decl.name_pos, "typedef name omitted");
    VarAttr local = *attr;
    if (check(p, TK___ATTRIBUTE__))
      attribute_list(p, decl.ty, false, &local);
    if (local.align) {
      decl.ty = copy_type(decl.ty);
      decl.ty->align_override = local.align;
    }
    char *name = get_ident(decl.name);
    reject_block_var_conflict(p, decl.name, name);
    push_scope(p, name)->type_def = decl.ty;
  }
}

static void create_param_lvars(Parser *p, Type *fty, ParamDeclArray *params) {
  assert(fty->func.count == params->len);
  for (int i = 0; i < fty->func.count; i++) {
    ParamDecl *param = &params->data[i];
    if (param->star)
      error_tok(param->star,
                "array size '*' is not allowed in a function definition");
    if (!param->name)
      error_tok(param->name_pos, "parameter name omitted");
    obj_array_push(&p->fn->obj->fn->locals, param->var);
  }
}

// This function matches gotos or labels-as-values with labels.
//
// We cannot resolve gotos as we parse a function because gotos
// can refer a label that appears later in the function.
// So, we need to do this after we parse the entire function.
static void resolve_goto_labels(FunctionContext *fn) {
  // Reverse order matches the old prepend-list resolution order.
  for (int i = fn->gotos.len - 1; i >= 0; i--) {
    PendingGoto *x = &fn->gotos.data[i];
    for (LabelStmt *y = fn->labels; y; y = y->goto_next) {
      if (!strcmp(x->label, y->label)) {
        *x->unique_label = y->unique_label;
        if (x->goto_stmt) {
          GotoStmt *g = x->goto_stmt;
          if (!vla_jump_legal(y->vla_chain, g->vla_chain, &g->vla_restore))
            error_tok(x->tok,
                      "jump into scope of identifier with variably modified "
                      "type");
        }
        break;
      }
    }

    if (*x->unique_label == NULL)
      error_tok(x->tok, "use of undeclared label");
  }

  free(fn->gotos.data);
  fn->gotos = (PendingGotoArray){};
  fn->labels = NULL;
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
    put_symbol(p, var);
  }

  bind_var(p, tok, name_str, var);
  after_declaration(p, var, attr);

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
      var->linkage == LINK_INTERNAL && is_incomplete_type(var->ty) &&
      !is_completable_array_type(var->ty))
    error_tok(tok, "tentative definition of %s has incomplete type", name_str);

  if (has_init && is_incomplete_enum_type(var->ty))
    error_tok(tok, "variable has incomplete type");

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
static bool parse_func_decl(Parser *p, VarAttr *attr, Declarator *decl,
                            bool is_global) {
  Type *ty = decl->ty;
  Token *tok = peek(p);
  Token *name_tok = decl->name;
  bool is_def = skip_attribute_lists(tok, true)->kind == TK_LBRACE;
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
    put_symbol(p, fn);
  }
  // C11 6.7.4: only file-scope declarations participate, even after the body.
  if (is_global && linkage == LINK_EXTERNAL &&
      (!attr->is_inline || attr->is_extern))
    fn->requires_external_definition = true;
  bind_var(p, name_tok, name_str, fn);
  after_declaration(p, fn, attr);

  if (!check(p, TK_LBRACE)) {
    return true;
  }

  // Function definition
  assert(fn->is_definition);
  Type *fty = fn->ty;
  if (is_incomplete_enum_type(fty->func.ret))
    error_tok(name_tok, "incomplete enum type");
  for (int i = 0; i < fty->func.count; i++) {
    if (is_incomplete_enum_type(fty->func.params[i]))
      error_tok(name_tok, "incomplete enum type");
  }
  fn->is_live = true;

  // Allocate Function data before parameters; prototypes keep fn == NULL.
  if (!fn->fn)
    fn->fn = calloc(1, sizeof(Function));
  Function *func = fn->fn;

  FunctionContext fn_ctx = {.obj = fn};
  FunctionContext *prev_fn = p->fn;
  p->fn = &fn_ctx;
  if (decl->param_scope) {
    decl->param_scope->next = p->scope;
    p->scope = decl->param_scope;
  } else {
    enter_scope(p);
  }
  create_param_lvars(p, decl->ty, &decl->params);
  func->param_count = func->locals.len;
  for (size_t i = 0; i < decl->param_locals.len; i++)
    obj_array_push(&func->locals, decl->param_locals.data[i]);
  expect(p, TK_LBRACE);

  Token *body_tok = peek(p);
  Expr *vla_seq = NULL;
  ObjArray computed_vla = {};
  for (int i = 0; i < decl->params.len; i++) {
    ParamDecl *param = &decl->params.data[i];
    if (!param->vla)
      continue;
    if (!vla_seq)
      vla_seq = new_seq(body_tok);
    compute_vla_size_impl(p, vla_seq, param->vla, param->name_pos,
                          &computed_vla);
  }
  free(computed_vla.data);
  Obj *func_name_str = new_string_literal(
      p, fn->name, array_of(ty_char, strlen(fn->name) + 1), body_tok);
  push_scope(p, "__func__")->var = func_name_str;
  push_scope(p, "__FUNCTION__")->var = func_name_str;
  Stmt *body = compound_stmt_body(p);
  if (vla_seq) {
    sema_expr(vla_seq);
    Stmt *vla_stmt = make_expr_stmt(vla_seq, body_tok);
    vla_stmt->next = as_block_stmt(body)->body;
    as_block_stmt(body)->body = vla_stmt;
  }
  func->body = body;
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
    if (check(p, TK_STATIC_ASSERT)) {
      static_assert_decl(p);
      continue;
    }

    VarAttr attr = {};
    Type *basety = declspec(p, &attr);

    if (attr.is_typedef) {
      parse_typedef(p, basety, &attr);
      continue;
    }

    declaration(p, basety, &attr, true);
  }

  finalize_tentative_definitions(tu);

  // A later extern can still require the body. Otherwise a skipped pure inline
  // definition's private initializers (including label addresses) must not
  // reach code generation.
  for (int i = 0; i < p->inline_objects.len; i++) {
    InlineObject item = p->inline_objects.data[i];
    if (should_skip_inline_definition(item.owner))
      item.object->is_live = false;
  }
  free(p->inline_objects.data);
}
