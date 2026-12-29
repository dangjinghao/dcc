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

static Obj *find_function(Obj *globals, const char *name) {
  for (Obj *o = globals; o; o = o->next)
    if (o->name && strcmp(o->name, name) == 0)
      return o;
  return NULL;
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

static Expr *check_value_probe(Obj *globals, const char *name,
                               CastKind cast_kind, ExprKind child_kind,
                               ValueCategory child_category,
                               TypeKind child_type, TypeKind value_type) {
  Expr *expr = check_probe(globals, name);
  check(expr->kind == ND_CAST && expr->category == VC_RVALUE &&
            expr->cast_kind == cast_kind && expr->ty &&
            expr->ty->kind == value_type,
        "value conversion wrapper mismatch");
  Expr *child = expr->lhs;
  check(child && child->kind == child_kind &&
            child->category == child_category && child->ty &&
            child->ty->kind == child_type,
        "value conversion child mismatch");
  return expr;
}

static ExprArray *check_call_args(Expr *call, int count) {
  check(call && call->kind == ND_FUNCALL && call->args.len == count &&
            (count == 0 ? call->args.data == NULL : call->args.data != NULL),
        "call argument count mismatch");
  return &call->args;
}

static void check_arg_cast(Expr *arg, CastKind kind, TypeKind type) {
  check(arg && arg->kind == ND_CAST && arg->cast_kind == kind && arg->ty &&
            arg->ty->kind == type,
        "argument conversion mismatch");
}

static Expr *check_int_lvalue_conversion(Expr *expr, const char *msg) {
  check(expr && expr->kind == ND_CAST && expr->category == VC_RVALUE &&
            expr->cast_kind == CAST_LVALUE_TO_RVALUE && expr->ty &&
            expr->ty->kind == TY_INT,
        msg);
  Expr *child = expr->lhs;
  check(child && child->kind == ND_VAR && child->category == VC_LVALUE &&
            child->ty && child->ty->kind == TY_INT,
        msg);
  return child;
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
    check(arg && arg->kind == ND_NUM && arg->val == (uint64_t)(i + 1),
          "argument order mismatch");
  }

  ExprArray *nested_args =
      check_call_args(check_probe(globals, "sem_nested_args"), 2);
  uint64_t expected = 1;
  for (int side = 0; side < 2; side++) {
    ExprArray *inner_args = check_call_args(nested_args->data[side], 2);
    array_for_index(inner_args, i) {
      Expr *arg = inner_args->data[i];
      check(arg && arg->kind == ND_NUM && arg->val == expected,
            "nested call argument mismatch");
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
  check(variadic_args->data[0]->kind == ND_NUM &&
            variadic_args->data[0]->val == 1,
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
  en->enumeration->integer_ty = ty_int;
  check(is_compatible(en, ty_int) && is_compatible(ty_int, en) &&
            !is_same_type(en, ty_int),
        "enum and int compatible but not same");
  Expr len = {};
  Type *vla = vla_of(ty_int, &len);
  Type *vu = composite_type(vla, array_of(ty_int, -1));
  check(vu && vu->kind == TY_VLA && vu->vla.len == &len,
        "VLA keeps metadata with unknown length");
  Type *vf = composite_type(vla, array_of(ty_int, 5));
  check(vf && vf->kind == TY_ARRAY && vf->array.len == 5,
        "VLA selects fixed length");
}

static Expr num_node_ty(uint64_t val, Type *ty) {
  Expr node = {};
  node.kind = ND_NUM;
  node.ty = ty;
  node.val = val;
  return node;
}

static Expr num_node(uint64_t val) { return num_node_ty(val, ty_int); }

static Expr binary_node(BinaryOp op, Type *ty, Expr *lhs, Expr *rhs) {
  Expr node = {};
  node.kind = ND_BINARY;
  node.binary_op = op;
  node.ty = ty;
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
  Expr one = num_node(1);
  Expr zero = num_node(0);
  Expr mod = binary_node(BO_MOD, ty_int, &one, &zero);

  EvalFailure failure = {};
  check(eval_ice(&mod, NULL, &failure) == EVAL_INVALID &&
            failure.node == &mod && failure.reason == EVAL_REASON_MOD_ZERO,
        "eval_ice with NULL out must reject remainder by zero");
  check_eval_failure(&mod, EVAL_REASON_MOD_ZERO,
                     "remainder by zero reason/location mismatch");

  Expr div = binary_node(BO_DIV, ty_int, &one, &zero);
  check_eval_failure(&div, EVAL_REASON_DIV_ZERO,
                     "division by zero reason/location mismatch");

  Expr max = num_node(2147483647);
  Expr add = binary_node(BO_ADD, ty_int, &max, &one);
  check_eval_failure(&add, EVAL_REASON_INT_OVERFLOW,
                     "signed add overflow reason/location mismatch");

  Expr min = num_node(0x80000000ULL);
  Expr neg1 = num_node(0xffffffffffffffffULL);
  Expr sub = binary_node(BO_SUB, ty_int, &min, &one);
  check_eval_failure(&sub, EVAL_REASON_INT_OVERFLOW,
                     "signed sub overflow reason/location mismatch");

  Expr mul = binary_node(BO_MUL, ty_int, &max, &max);
  check_eval_failure(&mul, EVAL_REASON_INT_OVERFLOW,
                     "signed mul overflow reason/location mismatch");

  Expr neg = {};
  neg.kind = ND_UNARY;
  neg.unary_op = UO_NEG;
  neg.ty = ty_int;
  neg.lhs = &min;
  check_eval_failure(&neg, EVAL_REASON_INT_OVERFLOW,
                     "signed neg overflow reason/location mismatch");

  Expr div_overflow = binary_node(BO_DIV, ty_int, &min, &neg1);
  check_eval_failure(&div_overflow, EVAL_REASON_INT_OVERFLOW,
                     "INT_MIN / -1 overflow reason/location mismatch");

  Expr mod_overflow = binary_node(BO_MOD, ty_int, &min, &neg1);
  check_eval_failure(&mod_overflow, EVAL_REASON_INT_OVERFLOW,
                     "INT_MIN % -1 overflow reason/location mismatch");

  Expr count32 = num_node(32);
  Expr shift_count = binary_node(BO_SHL, ty_int, &one, &count32);
  check_eval_failure(&shift_count, EVAL_REASON_SHIFT_COUNT,
                     "invalid shift count reason/location mismatch");

  Expr bit31 = num_node(31);
  Expr left_overflow = binary_node(BO_SHL, ty_int, &one, &bit31);
  check_eval_failure(&left_overflow, EVAL_REASON_LEFT_SHIFT,
                     "invalid left shift reason/location mismatch");

  Expr uone = num_node_ty(1, ty_uint);
  Expr umax = num_node_ty(4294967295u, ty_uint);
  Expr uadd = binary_node(BO_ADD, ty_uint, &umax, &uone);
  int64_t val = -1;
  check(eval_ice(&uadd, &val, &failure) == EVAL_OK && val == 0 &&
            failure.node == NULL && failure.reason == EVAL_REASON_NONE,
        "unsigned add must wrap without overflow");

  Expr uc = {};
  uc.kind = ND_CAST;
  uc.ty = ty_uchar;
  uc.cast_kind = CAST_EXPLICIT;
  Expr n300 = num_node(300);
  uc.lhs = &n300;
  check(eval_ice(&uc, &val, &failure) == EVAL_OK && val == 44,
        "explicit cast must preserve narrowing without overflow");

  Expr lhs_zero = num_node(0);
  Expr logand = binary_node(BO_LOGAND, ty_int, &lhs_zero, &add);
  val = -1;
  check(eval_ice(&logand, &val, NULL) == EVAL_OK && val == 0,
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
  Expr *comma_left = comma_expr->lhs;
  Expr *comma_right = comma_expr->rhs;
  check(comma_left && comma_right, "comma expression missing operands");
  check_binary(comma_left, BO_COMMA, "comma expression not left associative");
  check(comma_left->category == VC_RVALUE && comma_left->ty &&
            comma_left->ty->kind == TY_INT,
        "comma left expression type mismatch");
  Expr *a_var = check_int_lvalue_conversion(comma_left->lhs,
                                            "comma left operand mismatch");
  Expr *b_var = check_int_lvalue_conversion(comma_left->rhs,
                                            "comma left operand mismatch");
  Expr *c_var =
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
  Expr *deref =
      check_value_probe(tu1.globals, "sem_deref", CAST_LVALUE_TO_RVALUE,
                        ND_UNARY, VC_LVALUE, TY_INT, TY_INT);
  check_unary(deref->lhs, UO_DEREF, "object deref op mismatch");
  check_value_probe(tu1.globals, "sem_func_designator",
                    CAST_FUNCTION_TO_POINTER, ND_VAR, VC_FUNCTION, TY_FUNC,
                    TY_PTR);
  Expr *func_deref =
      check_value_probe(tu1.globals, "sem_func_deref", CAST_FUNCTION_TO_POINTER,
                        ND_UNARY, VC_FUNCTION, TY_FUNC, TY_PTR);
  check_unary(func_deref->lhs, UO_DEREF, "function deref op mismatch");
  check_value_probe(tu1.globals, "sem_array", CAST_ARRAY_TO_POINTER, ND_VAR,
                    VC_LVALUE, TY_ARRAY, TY_PTR);
  check_value_probe(tu1.globals, "sem_vla", CAST_ARRAY_TO_POINTER, ND_VAR,
                    VC_LVALUE, TY_VLA, TY_PTR);
  Expr *vol =
      check_value_probe(tu1.globals, "sem_volatile", CAST_LVALUE_TO_RVALUE,
                        ND_VAR, VC_LVALUE, TY_INT, TY_INT);
  check((vol->lhs->ty->quals & QUAL_VOLATILE) && !vol->ty->quals,
        "volatile read should strip top-level qualifiers");
  Expr *atom =
      check_value_probe(tu1.globals, "sem_atomic", CAST_LVALUE_TO_RVALUE,
                        ND_VAR, VC_LVALUE, TY_ATOMIC, TY_INT);
  check(!atom->ty->quals, "atomic read should strip atomic");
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
  check(assign->lhs && assign->lhs->ty &&
            (assign->lhs->ty->quals & QUAL_VOLATILE),
        "assignment lhs should keep volatile qualifier");
  check(assign->rhs && assign->rhs->kind == ND_CAST &&
            assign->rhs->cast_kind == CAST_FLOATING,
        "assignment rhs should use floating conversion");

  check_call_api(tu1.globals);

  Expr *shift = check_probe(tu1.globals, "sem_shift");
  check_binary(shift, BO_SHL, "shift kind/op mismatch");
  check(shift->category == VC_RVALUE && shift->ty && shift->ty->kind == TY_INT,
        "shift result type mismatch");
  check(shift->lhs && shift->lhs->ty && shift->lhs->ty->kind == TY_INT &&
            shift->rhs && shift->rhs->ty && shift->rhs->ty->kind == TY_ULONG,
        "shift operand promotion mismatch");

  Expr *add = check_probe(tu1.globals, "sem_add_int");
  check_binary(add, BO_ADD, "int addition kind/op mismatch");
  check(add->category == VC_RVALUE && add->ty && add->ty->kind == TY_INT,
        "int addition type mismatch");
  Expr *add_lhs = check_int_lvalue_conversion(add->lhs, "int add lhs mismatch");
  Expr *add_rhs = check_int_lvalue_conversion(add->rhs, "int add rhs mismatch");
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
  check(compound->category == VC_RVALUE && compound->ty &&
            compound->ty->kind == TY_INT && !compound->ty->quals &&
            compound->compute_ty && compound->compute_ty->kind == TY_DOUBLE,
        "compound multiply result/compute type mismatch");
  check(compound->lhs && compound->lhs->kind == ND_VAR &&
            compound->lhs->category == VC_LVALUE && compound->lhs->ty &&
            compound->lhs->ty->kind == TY_INT && compound->lhs->var &&
            strcmp(compound->lhs->var->name, "x") == 0,
        "compound multiply lhs should stay original lvalue");
  check(compound->rhs && compound->rhs->category == VC_RVALUE &&
            compound->rhs->ty && compound->rhs->ty->kind == TY_DOUBLE,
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
  check(diff->lhs && diff->lhs->ty && diff->lhs->ty->kind == TY_PTR &&
            diff->rhs && diff->rhs->ty && diff->rhs->ty->kind == TY_PTR,
        "pointer difference operands should keep pointer types");
  Expr *cmp = check_probe(tu1.globals, "sem_ptr_cmp");
  check_binary(cmp, BO_LT, "pointer comparison kind/op mismatch");
  check(cmp->lhs && cmp->lhs->ty && cmp->lhs->ty->kind == TY_PTR && cmp->rhs &&
            cmp->rhs->ty && cmp->rhs->ty->kind == TY_PTR,
        "pointer comparison operands should keep pointer types");
  return 0;
}
