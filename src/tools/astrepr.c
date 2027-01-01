#include "dcc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define array_string_item(X) [X] = #X

static char *ExprKind_string[] = {
#define X(kind, type, name) array_string_item(kind),
    EXPR_KINDS(X)
#undef X
};

static char *StmtKind_string[] = {
#define X(kind, type, name) array_string_item(kind),
    STMT_KINDS(X)
#undef X
};

static char *BinaryOp_string[] = {
    array_string_item(BO_ADD),          array_string_item(BO_SUB),
    array_string_item(BO_MUL),          array_string_item(BO_DIV),
    array_string_item(BO_MOD),          array_string_item(BO_BITAND),
    array_string_item(BO_BITOR),        array_string_item(BO_BITXOR),
    array_string_item(BO_SHL),          array_string_item(BO_SHR),
    array_string_item(BO_EQ),           array_string_item(BO_NE),
    array_string_item(BO_LT),           array_string_item(BO_LE),
    array_string_item(BO_LOGAND),       array_string_item(BO_LOGOR),
    array_string_item(BO_ASSIGN),       array_string_item(BO_COMMA),
    array_string_item(BO_ADD_ASSIGN),   array_string_item(BO_SUB_ASSIGN),
    array_string_item(BO_MUL_ASSIGN),   array_string_item(BO_DIV_ASSIGN),
    array_string_item(BO_MOD_ASSIGN),   array_string_item(BO_BITAND_ASSIGN),
    array_string_item(BO_BITOR_ASSIGN), array_string_item(BO_BITXOR_ASSIGN),
    array_string_item(BO_SHL_ASSIGN),   array_string_item(BO_SHR_ASSIGN),
};

static char *UnaryOp_string[] = {
    array_string_item(UO_NEG),      array_string_item(UO_BITNOT),
    array_string_item(UO_NOT),      array_string_item(UO_ADDR),
    array_string_item(UO_DEREF),    array_string_item(UO_POST_INC),
    array_string_item(UO_POST_DEC),
};

static char *TypeKind_string[] = {
    array_string_item(TY_VOID),   array_string_item(TY_BOOL),
    array_string_item(TY_CHAR),   array_string_item(TY_SCHAR),
    array_string_item(TY_UCHAR),  array_string_item(TY_SHORT),
    array_string_item(TY_USHORT), array_string_item(TY_INT),
    array_string_item(TY_UINT),   array_string_item(TY_LONG),
    array_string_item(TY_ULONG),  array_string_item(TY_LLONG),
    array_string_item(TY_ULLONG), array_string_item(TY_FLOAT),
    array_string_item(TY_DOUBLE), array_string_item(TY_LDOUBLE),
    array_string_item(TY_ENUM),   array_string_item(TY_PTR),
    array_string_item(TY_FUNC),   array_string_item(TY_ARRAY),
    array_string_item(TY_VLA),    array_string_item(TY_STRUCT),
    array_string_item(TY_UNION),  array_string_item(TY_ATOMIC),
};

static char *ValueCategory_string[] = {
    array_string_item(VC_NONE),
    array_string_item(VC_RVALUE),
    array_string_item(VC_LVALUE),
    array_string_item(VC_FUNCTION),
};

static char *CastKind_string[] = {
    array_string_item(CAST_NONE),
    array_string_item(CAST_EXPLICIT),
    array_string_item(CAST_LVALUE_TO_RVALUE),
    array_string_item(CAST_ARRAY_TO_POINTER),
    array_string_item(CAST_FUNCTION_TO_POINTER),
    array_string_item(CAST_INTEGRAL),
    array_string_item(CAST_FLOATING),
    array_string_item(CAST_POINTER),
    array_string_item(CAST_NOOP),
    array_string_item(CAST_TO_VOID),
};

static char *quals_string(int quals) {
  if (!quals)
    return "";
  char *buf = format("%s%s%s", quals & QUAL_CONST ? "const" : "",
                     quals & QUAL_VOLATILE ? " volatile" : "",
                     quals & QUAL_RESTRICT ? " restrict" : "");
  while (*buf == ' ')
    buf++;
  return buf;
}

#undef array_string_item

typedef struct {
  FILE *out;
  HashMap seen_obj;
  HashMap seen_expr;
  HashMap seen_stmt;
  HashMap seen_type;
  HashMap seen_member;
  HashMap seen_reloc;
} ReprCtx;

typedef struct {
  FILE *out;
  bool started;
  bool first;
} ChildList;

static void childlist_init(ChildList *cl, FILE *out) {
  cl->out = out;
  cl->started = false;
  cl->first = true;
}

static void childlist_add_start(ChildList *cl) {
  if (!cl->started) {
    fprintf(cl->out, ",\"children\":[");
    cl->started = true;
  }
  if (!cl->first)
    fputc(',', cl->out);
  cl->first = false;
}

static void childlist_close(ChildList *cl) {
  if (cl->started)
    fputc(']', cl->out);
}

static void json_write_string(FILE *out, const char *s) {
  fputc('"', out);
  if (!s) {
    fputc('"', out);
    return;
  }
  for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
    unsigned char c = *p;
    switch (c) {
    case '\\':
      fputs("\\\\", out);
      break;
    case '"':
      fputs("\\\"", out);
      break;
    case '\n':
      fputs("\\n", out);
      break;
    case '\r':
      fputs("\\r", out);
      break;
    case '\t':
      fputs("\\t", out);
      break;
    default:
      if (c < 0x20) {
        fprintf(out, "\\u%04x", c);
      } else {
        fputc(c, out);
      }
    }
  }
  fputc('"', out);
}

static bool seen_put(HashMap *map, void *ptr) {
  char *key = format("%p", ptr);
  if (hashmap_get(map, key))
    return true;
  hashmap_put(map, key, (void *)1);
  return false;
}

static void write_obj(ReprCtx *ctx, Obj *o);
static void write_expr(ReprCtx *ctx, Expr *n);
static void write_stmt(ReprCtx *ctx, Stmt *n);
static void write_type(ReprCtx *ctx, Type *ty);
static void write_member(ReprCtx *ctx, Member *mem);

static void write_expr_child(ReprCtx *ctx, ChildList *cl, Expr *n) {
  if (!n)
    return;
  childlist_add_start(cl);
  write_expr(ctx, n);
}

static void write_stmt_child(ReprCtx *ctx, ChildList *cl, Stmt *n) {
  if (!n)
    return;
  childlist_add_start(cl);
  write_stmt(ctx, n);
}

static void write_type_child(ReprCtx *ctx, ChildList *cl, Type *ty) {
  if (!ty)
    return;
  childlist_add_start(cl);
  write_type(ctx, ty);
}

static void write_obj_child(ReprCtx *ctx, ChildList *cl, Obj *o) {
  if (!o)
    return;
  childlist_add_start(cl);
  write_obj(ctx, o);
}

static void write_member_child(ReprCtx *ctx, ChildList *cl, Member *mem) {
  if (!mem)
    return;
  childlist_add_start(cl);
  write_member(ctx, mem);
}

// Statement lists are linked through next.
static void write_stmt_list(ReprCtx *ctx, ChildList *cl, Stmt *stmt) {
  for (Stmt *cur = stmt; cur; cur = cur->next) {
    childlist_add_start(cl);
    write_stmt(ctx, cur);
  }
}

// Switch case links are auxiliary references; never walk them via next.
static void write_case_list(ReprCtx *ctx, ChildList *cl, CaseStmt *n) {
  for (CaseStmt *cur = n; cur; cur = cur->case_next) {
    childlist_add_start(cl);
    write_stmt(ctx, &cur->base);
  }
}

static void write_type_array(ReprCtx *ctx, ChildList *cl, Type **types,
                             int count) {
  for (int i = 0; i < count; i++) {
    childlist_add_start(cl);
    write_type(ctx, types[i]);
  }
}

static void write_obj_list(ReprCtx *ctx, ChildList *cl, Obj *o) {
  for (Obj *cur = o; cur; cur = cur->next) {
    childlist_add_start(cl);
    write_obj(ctx, cur);
  }
}

static void write_obj_array(ReprCtx *ctx, ChildList *cl, ObjArray *objs,
                            int begin, int end) {
  for (int i = begin; i < end; i++) {
    childlist_add_start(cl);
    write_obj(ctx, objs->data[i]);
  }
}

static void write_member_list(ReprCtx *ctx, ChildList *cl, Member *mem) {
  for (Member *cur = mem; cur; cur = cur->next) {
    childlist_add_start(cl);
    write_member(ctx, cur);
  }
}

static void write_ref(FILE *out, const char *summary) {
  fprintf(out, "{\"name\":");
  json_write_string(out, summary);
  fprintf(out, "}");
}

static const char *obj_kind_suffix(ObjKind kind) {
  switch (kind) {
  case OBJ_LOCAL:
    return " (local)";
  case OBJ_FUNCTION:
    return " (func)";
  case OBJ_GLOBAL:
    return "";
  }
  return "";
}

static void write_obj(ReprCtx *ctx, Obj *o) {
  if (!o) {
    fprintf(ctx->out, "{\"name\":\"Obj(null)\"}");
    return;
  }
  const char *suffix = obj_kind_suffix(o->kind);
  if (seen_put(&ctx->seen_obj, o)) {
    char *summary =
        format("Obj(ref) %s%s", o->name ? o->name : "(anon)", suffix);
    write_ref(ctx->out, summary);
    return;
  }

  char *name = format("Obj %s%s", o->name ? o->name : "(anon)", suffix);

  fprintf(ctx->out, "{\"name\":");
  json_write_string(ctx->out, name);

  ChildList cl;
  childlist_init(&cl, ctx->out);

  if (o->ty) {
    childlist_add_start(&cl);
    write_type(ctx, o->ty);
  }

  if (o->kind == OBJ_FUNCTION && o->fn) {
    Function *fn = o->fn;
    if (fn->param_count > 0) {
      childlist_add_start(&cl);
      fprintf(ctx->out, "{\"name\":\"params\"");
      ChildList pl;
      childlist_init(&pl, ctx->out);
      write_obj_array(ctx, &pl, &fn->locals, 0, fn->param_count);
      childlist_close(&pl);
      fprintf(ctx->out, "}");
    }

    if (fn->locals.len > fn->param_count) {
      childlist_add_start(&cl);
      fprintf(ctx->out, "{\"name\":\"locals\"");
      ChildList ll;
      childlist_init(&ll, ctx->out);
      write_obj_array(ctx, &ll, &fn->locals, fn->param_count, fn->locals.len);
      childlist_close(&ll);
      fprintf(ctx->out, "}");
    }

    if (fn->body) {
      childlist_add_start(&cl);
      fprintf(ctx->out, "{\"name\":\"body\"");
      ChildList bl;
      childlist_init(&bl, ctx->out);
      childlist_add_start(&bl);
      write_stmt(ctx, fn->body);
      childlist_close(&bl);
      fprintf(ctx->out, "}");
    }
  } else if (o->kind == OBJ_GLOBAL && o->init) {
    // Only globals have an active init member.
    childlist_add_start(&cl);
    char *idata = format("*initialized*");
    fprintf(ctx->out, "{\"name\":");
    json_write_string(ctx->out, idata);
    fprintf(ctx->out, "}");
  }

  childlist_close(&cl);
  fprintf(ctx->out, "}");
}

static char *expr_label(Expr *n) {
  const char *kind = ExprKind_string[n->kind];
  char *label = ExprKind_string[n->kind];

  switch (n->kind) {
  case ND_UNARY: {
    UnaryExpr *unary = as_unary_expr(n);
    label = format("%s %s", kind, UnaryOp_string[unary->base.unary_op]);
    break;
  }
  case ND_BINARY: {
    BinaryExpr *binary = as_binary_expr(n);
    label = format("%s %s", kind, BinaryOp_string[binary->base.binary_op]);
    break;
  }
  case ND_ATOMIC_FETCH: {
    AtomicFetchExpr *fetch = as_atomic_fetch_expr(n);
    label = format("%s %s", kind, BinaryOp_string[fetch->base.binary_op]);
    break;
  }
  case ND_ATOMIC_FENCE: {
    AtomicFenceExpr *fence = as_atomic_fence_expr(n);
    label = format("%s %s", kind, fence->is_signal ? "signal" : "thread");
    break;
  }
  case ND_BIT_COUNT: {
    BitCountExpr *bit_count = as_bit_count_expr(n);
    label = format("%s %s", kind, bit_count->trailing ? "ctz" : "clz");
    break;
  }
  case ND_NUM:
    if (n->ty && is_flonum(n->ty)) {
      FloatExpr *num = as_float_expr(n);
      label = format("%s %Lg", kind, num->fval);
    } else {
      IntegerExpr *num = as_integer_expr(n);
      label = format("%s %llu", kind, (unsigned long long)num->val);
    }
    break;
  case ND_VAR: {
    VarExpr *var = as_var_expr(n);
    if (var->var && var->var->name)
      label = format("%s %s", kind, var->var->name);
    break;
  }
  default:
    break;
  }

  if (n->category != VC_NONE)
    label = format("%s %s", label, ValueCategory_string[n->category]);

  switch (n->kind) {
  case ND_CAST: {
    CastExpr *cast = as_cast_expr(n);
    label = format("%s %s", label, CastKind_string[cast->base.cast_kind]);
    break;
  }
  case ND_BINARY: {
    BinaryExpr *binary = as_binary_expr(n);
    if (is_compound_assign_op(binary->base.binary_op)) {
      CompoundAssignExpr *compound = as_compound_assign_expr(n);
      if (compound->compute_ty)
        label = format("%s compute=%s", label,
                       TypeKind_string[compound->compute_ty->kind]);
    }
    break;
  }
  default:
    break;
  }
  return label;
}

static char *stmt_label(Stmt *n) {
  const char *kind = StmtKind_string[n->kind];
  char *label = StmtKind_string[n->kind];

  switch (n->kind) {
  case ND_LABEL: {
    LabelStmt *stmt = as_label_stmt(n);
    if (stmt->label)
      label = format("%s %s", kind, stmt->label);
    break;
  }
  default:
    break;
  }
  return label;
}

static void write_cas(ReprCtx *ctx, ChildList *cl, CasExpr *n) {
  if (!n->cas_addr && !n->cas_old && !n->cas_new)
    return;
  childlist_add_start(cl);
  fprintf(ctx->out, "{\"name\":\"cas\"");
  ChildList casl;
  childlist_init(&casl, ctx->out);
  write_expr_child(ctx, &casl, n->cas_addr);
  write_expr_child(ctx, &casl, n->cas_old);
  write_expr_child(ctx, &casl, n->cas_new);
  write_expr_child(ctx, &casl, n->order.expr);
  write_expr_child(ctx, &casl, n->fail_order.expr);
  childlist_close(&casl);
  fprintf(ctx->out, "}");
}

static void write_expr(ReprCtx *ctx, Expr *n) {
  if (!n) {
    fprintf(ctx->out, "{\"name\":\"Node(null)\"}");
    return;
  }
  if (seen_put(&ctx->seen_expr, n)) {
    char *summary = format("Node(ref) %s", expr_label(n));
    write_ref(ctx->out, summary);
    return;
  }

  char *name = expr_label(n);
  fprintf(ctx->out, "{\"name\":");
  json_write_string(ctx->out, name);

  ChildList cl;
  childlist_init(&cl, ctx->out);

  // Read only the fields owned by the current expression kind.
  write_type_child(ctx, &cl, n->ty);

  switch (n->kind) {
  case ND_NULL_EXPR:
  case ND_FRAME_ADDRESS:
  case ND_NUM:
  case ND_LABEL_VAL:
    // label/unique_label/parent_fn are not syntax-tree children.
    break;
  case ND_VAR: {
    VarExpr *var = as_var_expr(n);
    write_obj_child(ctx, &cl, var->var);
    break;
  }
  case ND_VLA_PTR: {
    VlaPtrExpr *var = as_vla_ptr_expr(n);
    write_obj_child(ctx, &cl, var->var);
    break;
  }
  case ND_MEMZERO: {
    MemzeroExpr *memzero = as_memzero_expr(n);
    write_obj_child(ctx, &cl, memzero->var);
    break;
  }
  case ND_BINARY: {
    BinaryExpr *binary = as_binary_expr(n);
    write_expr_child(ctx, &cl, binary->lhs);
    write_expr_child(ctx, &cl, binary->rhs);
    break;
  }
  case ND_EXCH: {
    ExchExpr *exch = as_exch_expr(n);
    write_expr_child(ctx, &cl, exch->lhs);
    write_expr_child(ctx, &cl, exch->rhs);
    write_expr_child(ctx, &cl, exch->order.expr);
    break;
  }
  case ND_ATOMIC_FETCH: {
    AtomicFetchExpr *fetch = as_atomic_fetch_expr(n);
    write_expr_child(ctx, &cl, fetch->lhs);
    write_expr_child(ctx, &cl, fetch->rhs);
    write_expr_child(ctx, &cl, fetch->order.expr);
    break;
  }
  case ND_ATOMIC_LOAD: {
    AtomicLoadExpr *load = as_atomic_load_expr(n);
    write_expr_child(ctx, &cl, load->lhs);
    write_expr_child(ctx, &cl, load->order.expr);
    break;
  }
  case ND_ATOMIC_STORE: {
    AtomicStoreExpr *store = as_atomic_store_expr(n);
    write_expr_child(ctx, &cl, store->lhs);
    write_expr_child(ctx, &cl, store->rhs);
    write_expr_child(ctx, &cl, store->order.expr);
    break;
  }
  case ND_ATOMIC_FENCE: {
    AtomicFenceExpr *fence = as_atomic_fence_expr(n);
    write_expr_child(ctx, &cl, fence->order.expr);
    break;
  }
  case ND_VA_ARG: {
    VaArgExpr *va = as_va_arg_expr(n);
    write_expr_child(ctx, &cl, va->lhs);
    break;
  }
  case ND_VA_START: {
    VaStartExpr *va = as_va_start_expr(n);
    write_expr_child(ctx, &cl, va->lhs);
    write_expr_child(ctx, &cl, va->rhs);
    break;
  }
  case ND_VA_COPY: {
    VaCopyExpr *va = as_va_copy_expr(n);
    write_expr_child(ctx, &cl, va->lhs);
    write_expr_child(ctx, &cl, va->rhs);
    break;
  }
  case ND_EXPECT: {
    ExpectExpr *expect = as_expect_expr(n);
    write_expr_child(ctx, &cl, expect->value);
    write_expr_child(ctx, &cl, expect->expected);
    break;
  }
  case ND_BIT_COUNT: {
    BitCountExpr *bit_count = as_bit_count_expr(n);
    write_expr_child(ctx, &cl, bit_count->arg);
    break;
  }
  case ND_UNARY: {
    UnaryExpr *unary = as_unary_expr(n);
    write_expr_child(ctx, &cl, unary->lhs);
    break;
  }
  case ND_CAST: {
    CastExpr *cast = as_cast_expr(n);
    write_expr_child(ctx, &cl, cast->lhs);
    break;
  }
  case ND_ALLOCA: {
    AllocaExpr *alloca = as_alloca_expr(n);
    write_expr_child(ctx, &cl, alloca->lhs);
    break;
  }
  case ND_VA_END: {
    VaEndExpr *va = as_va_end_expr(n);
    write_expr_child(ctx, &cl, va->lhs);
    break;
  }
  case ND_COND: {
    CondExpr *cond = as_cond_expr(n);
    write_expr_child(ctx, &cl, cond->cond);
    write_expr_child(ctx, &cl, cond->then);
    write_expr_child(ctx, &cl, cond->_else);
    break;
  }
  case ND_MEMBER: {
    MemberExpr *member = as_member_expr(n);
    write_expr_child(ctx, &cl, member->lhs);
    write_member_child(ctx, &cl, member->member);
    break;
  }
  case ND_FUNCALL: {
    FuncallExpr *call = as_funcall_expr(n);
    write_expr_child(ctx, &cl, call->lhs);
    array_for_index(&call->args, idx) {
      childlist_add_start(&cl);
      write_expr(ctx, call->args.data[idx]);
    }
    break;
  }
  case ND_STMT_EXPR: {
    StmtExpr *stmt_expr = as_stmt_expr(n);
    write_stmt_list(ctx, &cl, stmt_expr->body);
    break;
  }
  case ND_CAS: {
    CasExpr *cas = as_cas_expr(n);
    write_cas(ctx, &cl, cas);
    break;
  }
  case ND__SEQ: {
    SeqExpr *seq = as_seq_expr(n);
    if (seq->_seq) {
      for (int idx = 0; idx < seq->_seq->len; idx++) {
        childlist_add_start(&cl);
        write_expr(ctx, seq->_seq->data[idx]);
      }
    }
    break;
  }
  }

  childlist_close(&cl);
  fprintf(ctx->out, "}");
}

static void write_stmt(ReprCtx *ctx, Stmt *n) {
  if (!n) {
    fprintf(ctx->out, "{\"name\":\"Node(null)\"}");
    return;
  }
  if (seen_put(&ctx->seen_stmt, n)) {
    char *summary = format("Node(ref) %s", stmt_label(n));
    write_ref(ctx->out, summary);
    return;
  }

  char *name = stmt_label(n);
  fprintf(ctx->out, "{\"name\":");
  json_write_string(ctx->out, name);

  ChildList cl;
  childlist_init(&cl, ctx->out);

  // Statement nodes own no type or category; traverse only statement fields.
  switch (n->kind) {
  case ND_GOTO:
  case ND_ASM:
    // goto_next/asm_str are not syntax-tree children.
    break;
  case ND_RETURN: {
    ReturnStmt *stmt = as_return_stmt(n);
    write_expr_child(ctx, &cl, stmt->expr);
    break;
  }
  case ND_EXPR_STMT: {
    ExprStmt *stmt = as_expr_stmt(n);
    write_expr_child(ctx, &cl, stmt->expr);
    break;
  }
  case ND_GOTO_EXPR: {
    GotoExprStmt *stmt = as_goto_expr_stmt(n);
    write_expr_child(ctx, &cl, stmt->expr);
    break;
  }
  case ND_IF: {
    IfStmt *stmt = as_if_stmt(n);
    write_expr_child(ctx, &cl, stmt->cond);
    write_stmt_child(ctx, &cl, stmt->then);
    write_stmt_child(ctx, &cl, stmt->_else);
    break;
  }
  case ND_BLOCK: {
    BlockStmt *stmt = as_block_stmt(n);
    write_stmt_list(ctx, &cl, stmt->body);
    break;
  }
  case ND_FOR: {
    ForStmt *stmt = as_for_stmt(n);
    write_expr_child(ctx, &cl, stmt->cond);
    write_stmt_child(ctx, &cl, stmt->then);
    write_stmt_child(ctx, &cl, stmt->init);
    write_expr_child(ctx, &cl, stmt->inc);
    break;
  }
  case ND_DO: {
    DoStmt *stmt = as_do_stmt(n);
    write_expr_child(ctx, &cl, stmt->cond);
    write_stmt_child(ctx, &cl, stmt->then);
    break;
  }
  case ND_SWITCH: {
    SwitchStmt *stmt = as_switch_stmt(n);
    write_expr_child(ctx, &cl, stmt->cond);
    write_stmt_child(ctx, &cl, stmt->then);
    write_case_list(ctx, &cl, stmt->case_next);
    if (stmt->default_case)
      write_stmt_child(ctx, &cl, &stmt->default_case->base);
    break;
  }
  case ND_CASE: {
    CaseStmt *stmt = as_case_stmt(n);
    write_stmt_child(ctx, &cl, stmt->stmt);
    break;
  }
  case ND_LABEL: {
    LabelStmt *stmt = as_label_stmt(n);
    write_stmt_child(ctx, &cl, stmt->stmt);
    break;
  }
  }

  childlist_close(&cl);
  fprintf(ctx->out, "}");
}

static void write_member(ReprCtx *ctx, Member *mem) {
  if (!mem) {
    fprintf(ctx->out, "{\"name\":\"Member(null)\"}");
    return;
  }
  if (seen_put(&ctx->seen_member, mem)) {
    char *summary =
        mem->name ? format("Member(ref) %.*s", mem->name->len, mem->name->loc)
                  : format("Member(ref) (anon)");
    write_ref(ctx->out, summary);
    return;
  }

  char *name = mem->name ? format("Member %.*s", mem->name->len, mem->name->loc)
                         : format("Member (anon)");
  fprintf(ctx->out, "{\"name\":");
  json_write_string(ctx->out, name);

  ChildList cl;
  childlist_init(&cl, ctx->out);

  if (mem->ty) {
    childlist_add_start(&cl);
    write_type(ctx, mem->ty);
  }

  childlist_close(&cl);
  fprintf(ctx->out, "}");
}

static void write_type(ReprCtx *ctx, Type *ty) {
  if (!ty) {
    fprintf(ctx->out, "{\"name\":\"Type(null)\"}");
    return;
  }
  const char *quals = quals_string(ty->quals);
  if (seen_put(&ctx->seen_type, ty)) {
    const char *k = TypeKind_string[ty->kind];
    char *summary = *quals ? format("Type(ref) %s size=%d align=%d quals=%s", k,
                                    type_size(ty), type_align(ty), quals)
                           : format("Type(ref) %s size=%d align=%d", k,
                                    type_size(ty), type_align(ty));
    write_ref(ctx->out, summary);
    return;
  }

  const char *k = TypeKind_string[ty->kind];
  char *name = *quals ? format("Type %s size=%d align=%d quals=%s", k,
                               type_size(ty), type_align(ty), quals)
                      : format("Type %s size=%d align=%d", k, type_size(ty),
                               type_align(ty));

  fprintf(ctx->out, "{\"name\":");
  json_write_string(ctx->out, name);

  ChildList cl;
  childlist_init(&cl, ctx->out);

  // The declaration fields are overlaid in a union; read only by kind.
  Type *base = NULL;
  if (ty->kind == TY_PTR)
    base = ty->ptr.base;
  else if (ty->kind == TY_ARRAY)
    base = ty->array.elem;
  else if (ty->kind == TY_VLA)
    base = ty->vla.elem;
  else if (ty->kind == TY_ATOMIC)
    base = ty->atomic.value;
  if (base) {
    childlist_add_start(&cl);
    write_type(ctx, base);
  }
  if (ty->kind == TY_FUNC) {
    if (ty->func.ret) {
      childlist_add_start(&cl);
      write_type(ctx, ty->func.ret);
    }
    if (ty->func.count > 0) {
      childlist_add_start(&cl);
      fprintf(ctx->out, "{\"name\":\"params\"");
      ChildList pl;
      childlist_init(&pl, ctx->out);
      write_type_array(ctx, &pl, ty->func.params, ty->func.count);
      childlist_close(&pl);
      fprintf(ctx->out, "}");
    }
  }
  if ((ty->kind == TY_STRUCT || ty->kind == TY_UNION) && ty->record->members) {
    childlist_add_start(&cl);
    fprintf(ctx->out, "{\"name\":\"members\"");
    ChildList ml;
    childlist_init(&ml, ctx->out);
    write_member_list(ctx, &ml, ty->record->members);
    childlist_close(&ml);
    fprintf(ctx->out, "}");
  }
  if (ty->kind == TY_VLA) {
    if (ty->vla.len) {
      childlist_add_start(&cl);
      write_expr(ctx, ty->vla.len);
    }
    if (ty->vla.size) {
      childlist_add_start(&cl);
      write_obj(ctx, ty->vla.size);
    }
  }

  childlist_close(&cl);
  fprintf(ctx->out, "}");
}

char *objrepr(Obj *o) {
  ReprCtx ctx = {.out = NULL};
  char *buf = NULL;
  size_t size = 0;
  ctx.out = open_memstream(&buf, &size);
  if (!ctx.out)
    return NULL;

  fprintf(ctx.out, "{\"name\":\"ObjRoot\"");
  ChildList cl;
  childlist_init(&cl, ctx.out);
  write_obj_list(&ctx, &cl, o);
  childlist_close(&cl);
  fprintf(ctx.out, "}");

  fflush(ctx.out);
  fclose(ctx.out);
  return buf;
}

char *exprrepr(Expr *n) {
  ReprCtx ctx = {.out = NULL};
  char *buf = NULL;
  size_t size = 0;
  ctx.out = open_memstream(&buf, &size);
  if (!ctx.out)
    return NULL;

  write_expr(&ctx, n);

  fflush(ctx.out);
  fclose(ctx.out);
  return buf;
}

char *typerepr(Type *ty) {
  ReprCtx ctx = {.out = NULL};
  char *buf = NULL;
  size_t size = 0;
  ctx.out = open_memstream(&buf, &size);
  if (!ctx.out)
    return NULL;

  write_type(&ctx, ty);

  fflush(ctx.out);
  fclose(ctx.out);
  return buf;
}

int main(int argc, char *argv[]) {
  if (argc < 2) {
    exit(1);
  }
  TranslationUnit tu = {};
  tu.tokens = tokenize_file(argv[1]);
  if (!tu.tokens.data)
    error("cannot read input file: %s", argv[1]);

  parse(&tu);
  char *s = objrepr(tu.globals);
  puts(s);
  return 0;
}
