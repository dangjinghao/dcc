#include "dcc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check(bool ok, const char *msg) {
  if (!ok) {
    fprintf(stderr, "parser test: %s\n", msg);
    exit(1);
  }
}

static TranslationUnit parse_file(char *path) {
  TranslationUnit tu = {};
  tu.tokens = tokenize_file(path);
  check(tu.tokens.data, "tokenize_file failed");
  parse(&tu);
  check(tu.globals, "parse produced no globals");
  return tu;
}

static Obj *find_global(Obj *globals, const char *name) {
  for (Obj *o = globals; o; o = o->next)
    if (o->name && strcmp(o->name, name) == 0)
      return o;
  return NULL;
}

static Obj *find_function(Obj *globals, const char *name) {
  Obj *o = find_global(globals, name);
  return o && o->kind == OBJ_FUNCTION ? o : NULL;
}

static Expr *check_probe(Obj *globals, const char *name) {
  Obj *fn = find_function(globals, name);
  check(fn && fn->fn && fn->fn->body, "missing expression probe");
  BlockStmt *block = as_block_stmt(fn->fn->body);
  check(block->base.kind == ND_BLOCK, "probe body should be a block statement");
  Stmt *stmt = block->body;
  while (stmt && stmt->next)
    stmt = stmt->next;
  check(stmt && (stmt->kind == ND_EXPR_STMT || stmt->kind == ND_RETURN),
        "statement kind mismatch");
  Expr *expr = stmt->kind == ND_EXPR_STMT ? as_expr_stmt(stmt)->expr
                                          : as_return_stmt(stmt)->expr;
  check(expr, "probe missing expression");
  return expr;
}

static void check_expr(Obj *globals, const char *name, ExprKind kind,
                       ValueCategory category, CastKind cast_kind) {
  Expr *expr = check_probe(globals, name);
  check(expr->kind == kind && expr->category == category &&
            expr->cast_kind == cast_kind,
        "expression metadata mismatch");
}

static CastExpr *check_value_probe(Obj *globals, const char *name,
                                   CastKind cast_kind, ExprKind child_kind,
                                   ValueCategory child_category,
                                   TypeKind child_type, TypeKind value_type) {
  Expr *expr = check_probe(globals, name);
  check(expr->kind == ND_CAST && expr->category == VC_RVALUE &&
            expr->cast_kind == cast_kind && expr->ty &&
            expr->ty->kind == value_type,
        "value conversion wrapper mismatch");
  CastExpr *cast = as_cast_expr(expr);
  Expr *child = cast->lhs;
  check(child && child->kind == child_kind &&
            child->category == child_category && child->ty &&
            child->ty->kind == child_type,
        "value conversion child mismatch");
  return cast;
}

static ExprArray *check_call_args(Expr *call, int count) {
  check(call && call->kind == ND_FUNCALL, "call argument count mismatch");
  FuncallExpr *fn = as_funcall_expr(call);
  check(fn->args.len == count &&
            (count == 0 ? fn->args.data == NULL : fn->args.data != NULL),
        "call argument count mismatch");
  return &fn->args;
}

static void check_arg_cast(Expr *arg, CastKind kind, TypeKind type) {
  check(arg && arg->kind == ND_CAST && arg->cast_kind == kind && arg->ty &&
            arg->ty->kind == type,
        "argument conversion mismatch");
}

static VarExpr *check_int_lvalue_conversion(Expr *expr, const char *msg) {
  check(expr && expr->kind == ND_CAST && expr->category == VC_RVALUE &&
            expr->cast_kind == CAST_LVALUE_TO_RVALUE && expr->ty &&
            expr->ty->kind == TY_INT,
        msg);
  CastExpr *cast = as_cast_expr(expr);
  Expr *child = cast->lhs;
  check(child && child->kind == ND_VAR && child->category == VC_LVALUE &&
            child->ty && child->ty->kind == TY_INT,
        msg);
  return as_var_expr(child);
}

static void check_call_api(Obj *globals) {
  ExprArray *fixed_args =
      check_call_args(check_probe(globals, "sem_fixed_call"), 1);
  check_arg_cast(fixed_args->data[0], CAST_FLOATING, TY_INT);

  check_call_args(check_probe(globals, "sem_empty_args"), 0);

  ExprArray *many_args =
      check_call_args(check_probe(globals, "sem_many_args"), 6);
  array_for_index(many_args, i) {
    Expr *arg = many_args->data[i];
    check(arg && arg->kind == ND_NUM, "argument order mismatch");
    IntegerExpr *num = as_integer_expr(arg);
    check(num->val == (uint64_t)(i + 1), "argument order mismatch");
  }

  ExprArray *nested_args =
      check_call_args(check_probe(globals, "sem_nested_args"), 2);
  uint64_t expected = 1;
  for (int side = 0; side < 2; side++) {
    ExprArray *inner_args = check_call_args(nested_args->data[side], 2);
    array_for_index(inner_args, i) {
      Expr *arg = inner_args->data[i];
      check(arg && arg->kind == ND_NUM, "nested call argument mismatch");
      IntegerExpr *num = as_integer_expr(arg);
      check(num->val == expected, "nested call argument mismatch");
      expected++;
    }
  }

  ExprArray *fixed_many_args =
      check_call_args(check_probe(globals, "sem_fixed_many_call"), 6);
  const CastKind fixed_casts[] = {
      CAST_FLOATING, CAST_FLOATING, CAST_INTEGRAL,
      CAST_INTEGRAL, CAST_INTEGRAL, CAST_FLOATING,
  };
  const TypeKind fixed_types[] = {
      TY_INT, TY_DOUBLE, TY_CHAR, TY_SHORT, TY_LONG, TY_FLOAT,
  };
  array_for_index(fixed_many_args, i) {
    check_arg_cast(fixed_many_args->data[i], fixed_casts[i], fixed_types[i]);
  }

  ExprArray *variadic_args =
      check_call_args(check_probe(globals, "sem_variadic_promote"), 4);
  check(variadic_args->data[0]->kind == ND_NUM,
        "fixed variadic argument mismatch");
  check(as_integer_expr(variadic_args->data[0])->val == 1,
        "fixed variadic argument mismatch");
  check_arg_cast(variadic_args->data[1], CAST_FLOATING, TY_DOUBLE);
  check_arg_cast(variadic_args->data[2], CAST_INTEGRAL, TY_INT);
  check_arg_cast(variadic_args->data[3], CAST_FLOATING, TY_DOUBLE);
}

static void check_type_api(void) {
  Type *unknown = pointer_to(array_of(ty_int, -1));
  Type *known = pointer_to(array_of(ty_int, 3));
  check(is_compatible(unknown, known) && is_compatible(known, unknown) &&
            !is_same_type(unknown, known),
        "unknown and known arrays compatible but not same");
  check(is_same_type(composite_type(unknown, known), known) &&
            is_same_type(composite_type(known, unknown), known),
        "composite fills known array length both directions");
  check(unknown->ptr.base->array.len < 0 && known->ptr.base->array.len == 3,
        "composite mutated pointer array inputs");
  Type *len2 = pointer_to(array_of(ty_int, 2));
  Type *len3 = pointer_to(array_of(ty_int, 3));
  check(!is_compatible(len2, len3) && !composite_type(len2, len3) &&
            !composite_type(len3, len2),
        "conflicting array lengths incompatible and non-composite");
  Type *params[] = {ty_int};
  Type *no_proto = func_type(ty_int, NULL, 0, FUNC_NO_PROTO);
  Type *fixed = func_type(ty_int, params, 1, FUNC_FIXED);
  check(is_compatible(no_proto, fixed) && is_compatible(fixed, no_proto) &&
            !is_same_type(no_proto, fixed),
        "no-proto and fixed compatible but not same");
  check(is_same_type(composite_type(no_proto, fixed), fixed) &&
            is_same_type(composite_type(fixed, no_proto), fixed),
        "composite keeps fixed prototype both directions");
  check(no_proto->func.kind == FUNC_NO_PROTO && no_proto->func.count == 0 &&
            fixed->func.kind == FUNC_FIXED && fixed->func.count == 1,
        "composite mutated function inputs");
  Type *en = enum_type();
  check(is_incomplete_enum_type(en) && !is_integer(en),
        "fresh enum starts incomplete");
  en->enumeration->state = TAG_DEFINING;
  en->enumeration->integer_ty = ty_int;
  check(is_incomplete_enum_type(en) && !is_integer(en),
        "defining enum stays incomplete even with integer_ty");
  en->enumeration->state = TAG_COMPLETE;
  check(!is_incomplete_enum_type(en) && is_integer(en) &&
            is_compatible(en, ty_int) && is_compatible(ty_int, en) &&
            !is_same_type(en, ty_int),
        "complete enum and int compatible but not same");
  NullExpr len = {};
  Type *vla = vla_of(ty_int, &len.base);
  Type *vu = composite_type(vla, array_of(ty_int, -1));
  check(vu && vu->kind == TY_VLA && vu->vla.len == &len.base,
        "VLA keeps metadata with unknown length");
  Type *vf = composite_type(vla, array_of(ty_int, 5));
  check(vf && vf->kind == TY_ARRAY && vf->array.len == 5,
        "VLA selects fixed length");
}

static void check_abi_type(Obj *globals, const char *name, ABIClass lo,
                           ABIClass hi, int gp, int sse) {
  Obj *obj = find_global(globals, name);
  check(obj && obj->ty, "missing ABI type probe");
  ABIClassification cls = classify_sysv(obj->ty);
  ABIRegCounts regs = abi_register_counts(cls);
  check(cls.lo == lo && cls.hi == hi, "ABI classification mismatch");
  check(regs.gp == gp && regs.sse == sse,
        "ABI register count mismatch");
}

static void check_abi_reg_class(Obj *globals, const char *name,
                                uint64_t expected) {
  Expr *expr = check_probe(globals, name);
  check(expr && expr->kind == ND_NUM, "ABI reg class probe kind mismatch");
  check(as_integer_expr(expr)->val == expected,
        "ABI reg class probe value mismatch");
}

static void check_abi_api(Obj *globals) {
  check_abi_type(globals, "abi_type_mixed_is", ABI_INTEGER, ABI_SSE, 1, 1);
  check_abi_type(globals, "abi_type_mixed_si", ABI_SSE, ABI_INTEGER, 1, 1);
  check_abi_type(globals, "abi_type_nested_array", ABI_SSE, ABI_INTEGER, 1,
                 1);
  check_abi_type(globals, "abi_type_packed", ABI_MEMORY, ABI_MEMORY, 0, 0);
  check_abi_type(globals, "abi_type_padding", ABI_INTEGER, ABI_NO_CLASS, 1,
                 0);
  check_abi_type(globals, "abi_type_bitfield", ABI_INTEGER, ABI_NO_CLASS, 1,
                 0);
  check_abi_type(globals, "abi_type_bitfield_hi", ABI_INTEGER, ABI_INTEGER,
                 2, 0);
  check_abi_type(globals, "abi_type_long_double", ABI_X87, ABI_X87UP, 0, 0);

  ABIClassification ld = classify_sysv(ty_ldouble);
  check(ld.lo == ABI_X87 && ld.hi == ABI_X87UP,
        "long double classification mismatch");
  ABIRegCounts ld_regs = abi_register_counts(ld);
  check(ld_regs.gp == 0 && ld_regs.sse == 0,
        "long double must not use argument registers");

  // A bit-field spanning the eightbyte boundary uses its actual bits.
  Type *bf = struct_type();
  Member bf_mem = {};
  Token bf_name = {};
  bf_mem.ty = ty_ullong;
  bf_mem.name = &bf_name;
  bf_mem.is_bitfield = true;
  bf_mem.bit_width = 8;
  bf_mem.bit_offset = 60;
  bf->record->members = &bf_mem;
  bf->record->size = 16;
  bf->record->align = 8;
  bf->record->state = TAG_COMPLETE;
  ABIClassification split = classify_sysv(bf);
  check(split.lo == ABI_INTEGER && split.hi == ABI_INTEGER,
        "straddling bit-field classification mismatch");

  // Unnamed bit-fields are padding and contribute NO_CLASS.
  bf_mem.name = NULL;
  ABIClassification padding = classify_sysv(bf);
  check(padding.lo == ABI_NO_CLASS && padding.hi == ABI_NO_CLASS,
        "unnamed bit-field should be padding");

  check_abi_reg_class(globals, "abi_reg_int", 0);
  check_abi_reg_class(globals, "abi_reg_double", 1);
  check_abi_reg_class(globals, "abi_reg_long_double", 2);
  check_abi_reg_class(globals, "abi_reg_mixed_is", 2);
  check_abi_reg_class(globals, "abi_reg_mixed_si", 2);
  check_abi_reg_class(globals, "abi_reg_nested_array", 2);
  check_abi_reg_class(globals, "abi_reg_packed", 2);
  check_abi_reg_class(globals, "abi_reg_padding", 0);
  check_abi_reg_class(globals, "abi_reg_bitfield", 0);
  check_abi_reg_class(globals, "abi_reg_long_double_struct", 2);
}

static IntegerExpr num_node_ty(uint64_t val, Type *ty) {
  IntegerExpr node = {};
  node.base.kind = ND_NUM;
  node.base.ty = ty;
  node.val = val;
  return node;
}

static IntegerExpr num_node(uint64_t val) { return num_node_ty(val, ty_int); }

static BinaryExpr binary_node(BinaryOp op, Type *ty, Expr *lhs, Expr *rhs) {
  BinaryExpr node = {};
  node.base.kind = ND_BINARY;
  node.base.binary_op = op;
  node.base.ty = ty;
  node.lhs = lhs;
  node.rhs = rhs;
  return node;
}

static void check_binary(Expr *node, BinaryOp op, const char *msg) {
  check(node && node->kind == ND_BINARY && node->binary_op == op, msg);
}

static void check_unary(Expr *node, UnaryOp op, const char *msg) {
  check(node && node->kind == ND_UNARY && node->unary_op == op, msg);
}

static void check_eval_failure(Expr *node, EvalReason reason, const char *msg) {
  int64_t val = -1;
  EvalFailure failure = {};
  check(eval_ice(node, &val, &failure) == EVAL_INVALID &&
            failure.node == node && failure.reason == reason,
        msg);
}

static void check_eval_api(void) {
  IntegerExpr one = num_node(1);
  IntegerExpr zero = num_node(0);
  BinaryExpr mod = binary_node(BO_MOD, ty_int, &one.base, &zero.base);

  EvalFailure failure = {};
  check(eval_ice(&mod.base, NULL, &failure) == EVAL_INVALID &&
            failure.node == &mod.base && failure.reason == EVAL_REASON_MOD_ZERO,
        "eval_ice with NULL out must reject remainder by zero");
  check_eval_failure(&mod.base, EVAL_REASON_MOD_ZERO,
                     "remainder by zero reason/location mismatch");

  BinaryExpr div = binary_node(BO_DIV, ty_int, &one.base, &zero.base);
  check_eval_failure(&div.base, EVAL_REASON_DIV_ZERO,
                     "division by zero reason/location mismatch");

  IntegerExpr max = num_node(2147483647);
  BinaryExpr add = binary_node(BO_ADD, ty_int, &max.base, &one.base);
  check_eval_failure(&add.base, EVAL_REASON_INT_OVERFLOW,
                     "signed add overflow reason/location mismatch");

  IntegerExpr min = num_node(0x80000000ULL);
  IntegerExpr neg1 = num_node(0xffffffffffffffffULL);
  BinaryExpr sub = binary_node(BO_SUB, ty_int, &min.base, &one.base);
  check_eval_failure(&sub.base, EVAL_REASON_INT_OVERFLOW,
                     "signed sub overflow reason/location mismatch");

  BinaryExpr mul = binary_node(BO_MUL, ty_int, &max.base, &max.base);
  check_eval_failure(&mul.base, EVAL_REASON_INT_OVERFLOW,
                     "signed mul overflow reason/location mismatch");

  UnaryExpr neg = {};
  neg.base.kind = ND_UNARY;
  neg.base.unary_op = UO_NEG;
  neg.base.ty = ty_int;
  neg.lhs = &min.base;
  check_eval_failure(&neg.base, EVAL_REASON_INT_OVERFLOW,
                     "signed neg overflow reason/location mismatch");

  BinaryExpr div_overflow = binary_node(BO_DIV, ty_int, &min.base, &neg1.base);
  check_eval_failure(&div_overflow.base, EVAL_REASON_INT_OVERFLOW,
                     "INT_MIN / -1 overflow reason/location mismatch");

  BinaryExpr mod_overflow = binary_node(BO_MOD, ty_int, &min.base, &neg1.base);
  check_eval_failure(&mod_overflow.base, EVAL_REASON_INT_OVERFLOW,
                     "INT_MIN % -1 overflow reason/location mismatch");

  IntegerExpr count32 = num_node(32);
  BinaryExpr shift_count =
      binary_node(BO_SHL, ty_int, &one.base, &count32.base);
  check_eval_failure(&shift_count.base, EVAL_REASON_SHIFT_COUNT,
                     "invalid shift count reason/location mismatch");

  IntegerExpr bit31 = num_node(31);
  BinaryExpr left_overflow =
      binary_node(BO_SHL, ty_int, &one.base, &bit31.base);
  check_eval_failure(&left_overflow.base, EVAL_REASON_LEFT_SHIFT,
                     "invalid left shift reason/location mismatch");

  IntegerExpr uone = num_node_ty(1, ty_uint);
  IntegerExpr umax = num_node_ty(4294967295u, ty_uint);
  BinaryExpr uadd = binary_node(BO_ADD, ty_uint, &umax.base, &uone.base);
  int64_t val = -1;
  check(eval_ice(&uadd.base, &val, &failure) == EVAL_OK && val == 0 &&
            failure.node == NULL && failure.reason == EVAL_REASON_NONE,
        "unsigned add must wrap without overflow");

  CastExpr uc = {};
  uc.base.kind = ND_CAST;
  uc.base.ty = ty_uchar;
  uc.base.cast_kind = CAST_EXPLICIT;
  IntegerExpr n300 = num_node(300);
  uc.lhs = &n300.base;
  check(eval_ice(&uc.base, &val, &failure) == EVAL_OK && val == 44,
        "explicit cast must preserve narrowing without overflow");

  IntegerExpr lhs_zero = num_node(0);
  BinaryExpr logand = binary_node(BO_LOGAND, ty_int, &lhs_zero.base, &add.base);
  val = -1;
  check(eval_ice(&logand.base, &val, NULL) == EVAL_OK && val == 0,
        "short-circuited 0 && (2147483647 + 1) must evaluate to zero");
}

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "usage: %s <parser-input>\n", argv[0]);
    return 1;
  }

  check_type_api();
  check_eval_api();

  TranslationUnit tu1 = parse_file(argv[1]);
  TranslationUnit tu2 = parse_file(argv[1]);

  check(tu1.globals != tu2.globals, "translation units share globals");
  Obj *a = tu1.globals;
  Obj *b = tu2.globals;
  bool saw_anon = false;
  while (a && b) {
    check(a != b, "translation units share a global object");
    check(a->name && b->name, "global object missing name");
    check(strcmp(a->name, b->name) == 0,
          "global object names differ between parses");
    check(a->kind == b->kind, "global object kinds differ between parses");
    check(a->kind != OBJ_LOCAL, "local object in global list");
    if (a->kind == OBJ_FUNCTION) {
      // Prototypes have fn == NULL; both parses must agree.
      check((a->fn != NULL) == (b->fn != NULL),
            "function definition data differs between parses");
    }
    if (strncmp(a->name, ".L..", 4) == 0)
      saw_anon = true;
    a = a->next;
    b = b->next;
  }
  check(!a && !b, "global object list lengths differ");
  check(saw_anon, "expected anonymous global object names");

  Obj *f = NULL;
  Obj *g = NULL;
  Obj *comma = NULL;
  Obj *no_proto = NULL;
  Obj *fixed_zero = NULL;
  Obj *variadic = NULL;
  Obj *ellipsis_only = NULL;
  for (Obj *o = tu1.globals; o; o = o->next) {
    if (o->name && strcmp(o->name, "f") == 0)
      f = o;
    if (o->name && strcmp(o->name, "g") == 0)
      g = o;
    if (o->name && strcmp(o->name, "comma") == 0)
      comma = o;
    if (o->name && strcmp(o->name, "no_proto") == 0)
      no_proto = o;
    if (o->name && strcmp(o->name, "fixed_zero") == 0)
      fixed_zero = o;
    if (o->name && strcmp(o->name, "variadic") == 0)
      variadic = o;
    if (o->name && strcmp(o->name, "ellipsis_only") == 0)
      ellipsis_only = o;
  }
  check(f && f->kind == OBJ_FUNCTION, "missing function f");
  check(f->ty->kind == TY_FUNC, "f type kind mismatch");
  check(f->ty->func.kind == FUNC_FIXED, "f should be a fixed prototype");
  check(f->ty->func.count == 1, "f signature parameter count mismatch");
  check(f->ty->func.params && f->ty->func.params[0] == ty_int,
        "f signature parameter type mismatch");

  check(g && g->kind == OBJ_FUNCTION, "missing function g");
  check(g->fn, "missing function definition data for g");
  check(g->fn->body, "g missing function body");
  check(g->ty->kind == TY_FUNC, "g type kind mismatch");
  check(g->ty->func.kind == FUNC_FIXED, "g should be a fixed prototype");
  check(g->ty->func.count == 1, "g signature parameter count mismatch");
  check(g->ty->func.params && g->ty->func.params[0] == ty_int,
        "g signature parameter type mismatch");
  check(g->fn->param_count == g->ty->func.count, "g parameter count mismatch");
  check(g->fn->locals.len > g->fn->param_count, "g missing local variables");
  check(g->fn->locals.data[0]->kind == OBJ_LOCAL, "g parameter kind mismatch");
  check(strcmp(g->fn->locals.data[0]->name, "n") == 0,
        "g parameter declaration order mismatch");

  const char *expected_locals[] = {"arr", "s", "vla"};
  int next_local = 0;
  for (int i = g->fn->param_count; i < g->fn->locals.len; i++) {
    Obj *local = g->fn->locals.data[i];
    check(local->kind == OBJ_LOCAL, "g local kind mismatch");
    const char *name = local->name;
    if (!name || !name[0])
      continue;
    check(next_local < 3 && strcmp(name, expected_locals[next_local]) == 0,
          "g local declaration order mismatch");
    next_local++;
  }
  check(next_local == 3, "g local variables missing");

  check(comma && comma->kind == OBJ_FUNCTION, "missing function comma");
  check(comma->fn, "missing function definition data for comma");
  check(comma->fn->body, "comma missing function body");
  check(comma->ty->kind == TY_FUNC, "comma type kind mismatch");
  check(comma->ty->func.kind == FUNC_FIXED,
        "comma should be a fixed prototype");
  check(comma->ty->func.count == 3, "comma signature parameter count mismatch");
  check(comma->ty->func.params, "comma signature parameters missing");
  for (int i = 0; i < 3; i++)
    check(comma->ty->func.params[i]->kind == TY_INT,
          "comma signature parameter type mismatch");
  check(comma->fn->param_count == 3, "comma parameter count mismatch");
  const char *comma_params[] = {"a", "b", "c"};
  for (int i = 0; i < 3; i++) {
    Obj *param = comma->fn->locals.data[i];
    check(param->kind == OBJ_LOCAL, "comma parameter kind mismatch");
    check(strcmp(param->name, comma_params[i]) == 0,
          "comma parameter declaration order mismatch");
  }
  Stmt *stmt = as_block_stmt(comma->fn->body)->body;
  check(stmt, "comma missing first statement");
  check(stmt->kind == ND_EXPR_STMT, "comma first statement kind mismatch");
  ExprStmt *expr_stmt = as_expr_stmt(stmt);
  check(expr_stmt->expr, "comma missing expression");
  Expr *comma_expr = expr_stmt->expr;
  check_binary(comma_expr, BO_COMMA, "comma expression kind/op mismatch");
  check(comma_expr->category == VC_RVALUE && comma_expr->ty &&
            comma_expr->ty->kind == TY_INT,
        "comma expression type mismatch");
  BinaryExpr *comma_bin = as_binary_expr(comma_expr);
  Expr *comma_left = comma_bin->lhs;
  Expr *comma_right = comma_bin->rhs;
  check(comma_left && comma_right, "comma expression missing operands");
  check_binary(comma_left, BO_COMMA, "comma expression not left associative");
  check(comma_left->category == VC_RVALUE && comma_left->ty &&
            comma_left->ty->kind == TY_INT,
        "comma left expression type mismatch");
  BinaryExpr *left_comma = as_binary_expr(comma_left);
  VarExpr *a_var = check_int_lvalue_conversion(left_comma->lhs,
                                               "comma left operand mismatch");
  VarExpr *b_var = check_int_lvalue_conversion(left_comma->rhs,
                                               "comma left operand mismatch");
  VarExpr *c_var =
      check_int_lvalue_conversion(comma_right, "comma right operand mismatch");
  check(a_var->var && strcmp(a_var->var->name, "a") == 0 && b_var->var &&
            strcmp(b_var->var->name, "b") == 0 && c_var->var &&
            strcmp(c_var->var->name, "c") == 0,
        "comma operand variable mismatch");

  check(no_proto && no_proto->kind == OBJ_FUNCTION, "missing no_proto");
  check(no_proto->ty->kind == TY_FUNC, "no_proto type kind mismatch");
  check(no_proto->ty->func.kind == FUNC_NO_PROTO,
        "no_proto should have no prototype");

  check(fixed_zero && fixed_zero->kind == OBJ_FUNCTION, "missing fixed_zero");
  check(fixed_zero->ty->kind == TY_FUNC, "fixed_zero type kind mismatch");
  check(fixed_zero->ty->func.kind == FUNC_FIXED,
        "fixed_zero should be a fixed prototype");
  check(fixed_zero->ty->func.count == 0, "fixed_zero should take no params");

  check(variadic && variadic->kind == OBJ_FUNCTION, "missing variadic");
  check(variadic->ty->kind == TY_FUNC, "variadic type kind mismatch");
  check(variadic->ty->func.kind == FUNC_VARIADIC,
        "variadic should be variadic");
  check(variadic->ty->func.count == 1, "variadic param count mismatch");

  check(ellipsis_only && ellipsis_only->kind == OBJ_FUNCTION,
        "missing ellipsis_only");
  check(ellipsis_only->ty->kind == TY_FUNC, "ellipsis_only type kind mismatch");
  check(ellipsis_only->ty->func.kind == FUNC_VARIADIC,
        "ellipsis_only should be variadic");
  check(ellipsis_only->ty->func.count == 0,
        "ellipsis_only param count mismatch");

  check_value_probe(tu1.globals, "sem_var", CAST_LVALUE_TO_RVALUE, ND_VAR,
                    VC_LVALUE, TY_INT, TY_INT);
  CastExpr *deref =
      check_value_probe(tu1.globals, "sem_deref", CAST_LVALUE_TO_RVALUE,
                        ND_UNARY, VC_LVALUE, TY_INT, TY_INT);
  check_unary(deref->lhs, UO_DEREF, "object deref op mismatch");
  check_value_probe(tu1.globals, "sem_func_designator",
                    CAST_FUNCTION_TO_POINTER, ND_VAR, VC_FUNCTION, TY_FUNC,
                    TY_PTR);
  CastExpr *func_deref =
      check_value_probe(tu1.globals, "sem_func_deref", CAST_FUNCTION_TO_POINTER,
                        ND_UNARY, VC_FUNCTION, TY_FUNC, TY_PTR);
  check_unary(func_deref->lhs, UO_DEREF, "function deref op mismatch");
  check_value_probe(tu1.globals, "sem_array", CAST_ARRAY_TO_POINTER, ND_VAR,
                    VC_LVALUE, TY_ARRAY, TY_PTR);
  check_value_probe(tu1.globals, "sem_vla", CAST_ARRAY_TO_POINTER, ND_VAR,
                    VC_LVALUE, TY_VLA, TY_PTR);
  CastExpr *vol =
      check_value_probe(tu1.globals, "sem_volatile", CAST_LVALUE_TO_RVALUE,
                        ND_VAR, VC_LVALUE, TY_INT, TY_INT);
  check((vol->lhs->ty->quals & QUAL_VOLATILE) && !vol->base.ty->quals,
        "volatile read should strip top-level qualifiers");
  CastExpr *atom =
      check_value_probe(tu1.globals, "sem_atomic", CAST_LVALUE_TO_RVALUE,
                        ND_VAR, VC_LVALUE, TY_ATOMIC, TY_INT);
  check(!atom->base.ty->quals, "atomic read should strip atomic");
  check_expr(tu1.globals, "sem_explicit", ND_CAST, VC_RVALUE, CAST_EXPLICIT);
  check_expr(tu1.globals, "sem_implicit_int", ND_CAST, VC_RVALUE,
             CAST_INTEGRAL);
  check_expr(tu1.globals, "sem_implicit_float", ND_CAST, VC_RVALUE,
             CAST_FLOATING);
  check_expr(tu1.globals, "sem_implicit_ptr", ND_CAST, VC_RVALUE, CAST_POINTER);

  Expr *assign = check_probe(tu1.globals, "sem_assign_volatile");
  check_binary(assign, BO_ASSIGN, "assignment kind/op mismatch");
  check(assign->ty && assign->ty->kind == TY_INT && !assign->ty->quals,
        "assignment result should strip top-level qualifiers");
  BinaryExpr *assign_node = as_binary_expr(assign);
  check(assign_node->lhs && assign_node->lhs->ty &&
            (assign_node->lhs->ty->quals & QUAL_VOLATILE),
        "assignment lhs should keep volatile qualifier");
  check(assign_node->rhs && assign_node->rhs->kind == ND_CAST &&
            assign_node->rhs->cast_kind == CAST_FLOATING,
        "assignment rhs should use floating conversion");

  check_call_api(tu1.globals);
  check_abi_api(tu1.globals);

  Expr *shift = check_probe(tu1.globals, "sem_shift");
  check_binary(shift, BO_SHL, "shift kind/op mismatch");
  check(shift->category == VC_RVALUE && shift->ty && shift->ty->kind == TY_INT,
        "shift result type mismatch");
  BinaryExpr *shift_node = as_binary_expr(shift);
  check(shift_node->lhs && shift_node->lhs->ty &&
            shift_node->lhs->ty->kind == TY_INT && shift_node->rhs &&
            shift_node->rhs->ty && shift_node->rhs->ty->kind == TY_ULONG,
        "shift operand promotion mismatch");

  Expr *add = check_probe(tu1.globals, "sem_add_int");
  check_binary(add, BO_ADD, "int addition kind/op mismatch");
  check(add->category == VC_RVALUE && add->ty && add->ty->kind == TY_INT,
        "int addition type mismatch");
  BinaryExpr *add_node = as_binary_expr(add);
  VarExpr *add_lhs =
      check_int_lvalue_conversion(add_node->lhs, "int add lhs mismatch");
  VarExpr *add_rhs =
      check_int_lvalue_conversion(add_node->rhs, "int add rhs mismatch");
  check(add_lhs->var && strcmp(add_lhs->var->name, "x") == 0 && add_rhs->var &&
            strcmp(add_rhs->var->name, "y") == 0,
        "int add operands mismatch");

  Expr *narrow = check_probe(tu1.globals, "sem_narrow_bitfield");
  check(narrow->category == VC_RVALUE && narrow->ty &&
            narrow->ty->kind == TY_INT,
        "narrow unsigned bitfield should promote to int");
  Expr *wide = check_probe(tu1.globals, "sem_wide_bitfield");
  check(wide->category == VC_RVALUE && wide->ty && wide->ty->kind == TY_UINT,
        "32-bit unsigned bitfield should stay unsigned int");

  Expr *compound = check_probe(tu1.globals, "sem_compound_mul");
  check_binary(compound, BO_MUL_ASSIGN, "compound multiply kind/op mismatch");
  CompoundAssignExpr *compound_node = as_compound_assign_expr(compound);
  check(compound->category == VC_RVALUE && compound->ty &&
            compound->ty->kind == TY_INT && !compound->ty->quals &&
            compound_node->compute_ty &&
            compound_node->compute_ty->kind == TY_DOUBLE,
        "compound multiply result/compute type mismatch");
  check(compound_node->base.lhs && compound_node->base.lhs->kind == ND_VAR &&
            compound_node->base.lhs->category == VC_LVALUE &&
            compound_node->base.lhs->ty &&
            compound_node->base.lhs->ty->kind == TY_INT,
        "compound multiply lhs should stay original lvalue");
  VarExpr *compound_lhs = as_var_expr(compound_node->base.lhs);
  check(compound_lhs->var && strcmp(compound_lhs->var->name, "x") == 0,
        "compound multiply lhs should stay original lvalue");
  check(compound_node->base.rhs &&
            compound_node->base.rhs->category == VC_RVALUE &&
            compound_node->base.rhs->ty &&
            compound_node->base.rhs->ty->kind == TY_DOUBLE,
        "compound multiply rhs should be converted value");

  Expr *cond_ptr = check_probe(tu1.globals, "sem_cond_ptr");
  check(cond_ptr->kind == ND_COND && cond_ptr->ty &&
            cond_ptr->ty->kind == TY_PTR && cond_ptr->ty->ptr.base &&
            cond_ptr->ty->ptr.base->kind == TY_INT &&
            cond_ptr->ty->ptr.base->quals == (QUAL_CONST | QUAL_VOLATILE),
        "conditional common pointer qualifiers mismatch");
  Expr *cond_arr = check_probe(tu1.globals, "sem_cond_array_ptr");
  check(cond_arr->kind == ND_COND && cond_arr->ty &&
            cond_arr->ty->kind == TY_PTR && cond_arr->ty->ptr.base &&
            cond_arr->ty->ptr.base->kind == TY_ARRAY &&
            cond_arr->ty->ptr.base->array.len == 3,
        "conditional composite pointer type mismatch");

  Expr *diff = check_probe(tu1.globals, "sem_ptr_diff");
  check_binary(diff, BO_SUB, "pointer difference kind/op mismatch");
  check(diff->ty && diff->ty->kind == TY_LONG,
        "pointer difference should have long result");
  BinaryExpr *diff_node = as_binary_expr(diff);
  check(diff_node->lhs && diff_node->lhs->ty &&
            diff_node->lhs->ty->kind == TY_PTR && diff_node->rhs &&
            diff_node->rhs->ty && diff_node->rhs->ty->kind == TY_PTR,
        "pointer difference operands should keep pointer types");
  Expr *cmp = check_probe(tu1.globals, "sem_ptr_cmp");
  check_binary(cmp, BO_LT, "pointer comparison kind/op mismatch");
  BinaryExpr *cmp_node = as_binary_expr(cmp);
  check(cmp_node->lhs && cmp_node->lhs->ty &&
            cmp_node->lhs->ty->kind == TY_PTR && cmp_node->rhs &&
            cmp_node->rhs->ty && cmp_node->rhs->ty->kind == TY_PTR,
        "pointer comparison operands should keep pointer types");
  return 0;
}
