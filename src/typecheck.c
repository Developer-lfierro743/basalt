#include "typecheck.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>

static const char* type_kind_name(TypeKind k) {
    switch (k) {
        case TYPE_WHOLE: return "whole"; case TYPE_FRACTION: return "fraction";
        case TYPE_TRUTH: return "truth"; case TYPE_TEXT: return "text";
        case TYPE_VOID: return "void"; case TYPE_LIST: return "list";
        case TYPE_CUSTOM: return "custom"; default: return "unknown";
    }
}

static bool type_equal(Type* a, Type* b) {
    if (!a || !b) return a == b;
    if (a->kind != b->kind) return false;
    if (a->kind == TYPE_LIST) return type_equal(a->inner, b->inner);
    if (a->kind == TYPE_CUSTOM) return a->name.len == b->name.len && memcmp(a->name.ptr, b->name.ptr, a->name.len) == 0;
    return true;
}

static void ensure_cap(void*** keys, void*** vals, size_t* cap, size_t* count) {
    if (*cap == 0) {
        *cap = 8;
        *keys = calloc(*cap, sizeof(void*));
        *vals = calloc(*cap, sizeof(void*));
    } else if (*count >= *cap) {
        *cap *= 2;
        *keys = realloc(*keys, *cap * sizeof(void*));
        *vals = realloc(*vals, *cap * sizeof(void*));
    }
}

TypeEnv* type_env_create(Arena* arena, TypeEnv* parent) {
    (void)arena;
    TypeEnv* env = calloc(1, sizeof(TypeEnv));
    env->parent = parent;
    return env;
}

void type_env_define_type(TypeEnv* env, const char* name, Type* type) {
    ensure_cap((void***)&env->type_keys, (void***)&env->type_values, &env->type_capacity, &env->type_count);
    env->type_keys[env->type_count] = name;
    env->type_values[env->type_count] = type;
    env->type_count++;
}

Type* type_env_lookup_type(TypeEnv* env, const char* name) {
    for (TypeEnv* e = env; e; e = e->parent) {
        for (size_t i = 0; i < e->type_count; i++) {
            if (strcmp(e->type_keys[i], name) == 0) return e->type_values[i];
        }
    }
    return NULL;
}

Type* type_env_lookup_type_slice(TypeEnv* env, StrSlice name) {
    for (TypeEnv* e = env; e; e = e->parent) {
        for (size_t i = 0; i < e->type_count; i++) {
            if (e->type_keys[i] && strlen(e->type_keys[i]) == name.len && memcmp(e->type_keys[i], name.ptr, name.len) == 0) return e->type_values[i];
        }
    }
    return NULL;
}

void type_env_define_var(TypeEnv* env, const char* name, Type* type) {
    ensure_cap((void***)&env->var_keys, (void***)&env->var_values, &env->var_capacity, &env->var_count);
    env->var_keys[env->var_count] = name;
    env->var_values[env->var_count] = type;
    env->var_count++;
}

void type_env_define_var_slice(TypeEnv* env, StrSlice name, Type* type) {
    char* key = calloc(name.len + 1, 1);
    memcpy(key, name.ptr, name.len);
    type_env_define_var(env, key, type);
}

Type* type_env_lookup_var(TypeEnv* env, const char* name) {
    for (TypeEnv* e = env; e; e = e->parent) {
        for (size_t i = 0; i < e->var_count; i++) {
            if (e->var_keys[i] && strcmp(e->var_keys[i], name) == 0) return e->var_values[i];
        }
    }
    return NULL;
}

Type* type_env_lookup_var_slice(TypeEnv* env, StrSlice name) {
    for (TypeEnv* e = env; e; e = e->parent) {
        for (size_t i = 0; i < e->var_count; i++) {
            if (e->var_keys[i] && strlen(e->var_keys[i]) == name.len && memcmp(e->var_keys[i], name.ptr, name.len) == 0) return e->var_values[i];
        }
    }
    return NULL;
}

void type_env_define_func(TypeEnv* env, const char* name, Type* return_type, Type** param_types, size_t param_count) {
    ensure_cap((void***)&env->func_keys, (void***)&env->func_values, &env->func_capacity, &env->func_count);
    env->func_keys[env->func_count] = name;
    FuncSig* sig = calloc(1, sizeof(FuncSig));
    sig->return_type = return_type;
    sig->param_types = param_types;
    sig->param_count = param_count;
    env->func_values[env->func_count] = sig;
    env->func_count++;
}

bool type_env_lookup_func(TypeEnv* env, const char* name, Type** out_return_type, Type*** out_param_types, size_t* out_param_count) {
    for (TypeEnv* e = env; e; e = e->parent) {
        for (size_t i = 0; i < e->func_count; i++) {
            if (e->func_keys[i] && strcmp(e->func_keys[i], name) == 0) {
                *out_return_type = e->func_values[i]->return_type;
                *out_param_types = e->func_values[i]->param_types;
                *out_param_count = e->func_values[i]->param_count;
                return true;
            }
        }
    }
    return false;
}

bool type_env_lookup_func_slice(TypeEnv* env, StrSlice name, Type** out_return_type, Type*** out_param_types, size_t* out_param_count) {
    for (TypeEnv* e = env; e; e = e->parent) {
        for (size_t i = 0; i < e->func_count; i++) {
            if (e->func_keys[i] && strlen(e->func_keys[i]) == name.len && memcmp(e->func_keys[i], name.ptr, name.len) == 0) {
                *out_return_type = e->func_values[i]->return_type;
                *out_param_types = e->func_values[i]->param_types;
                *out_param_count = e->func_values[i]->param_count;
                return true;
            }
        }
    }
    return false;
}

TypeChecker* type_checker_create(Arena* arena) {
    (void)arena;
    TypeChecker* tc = calloc(1, sizeof(TypeChecker));
    tc->arena = arena;
    tc->env = type_env_create(arena, NULL);
    tc->had_error = false;

    /* Built-in types */
    Type* t_whole = calloc(1, sizeof(Type)); t_whole->kind = TYPE_WHOLE;
    Type* t_fraction = calloc(1, sizeof(Type)); t_fraction->kind = TYPE_FRACTION;
    Type* t_truth = calloc(1, sizeof(Type)); t_truth->kind = TYPE_TRUTH;
    Type* t_text = calloc(1, sizeof(Type)); t_text->kind = TYPE_TEXT;
    Type* t_void = calloc(1, sizeof(Type)); t_void->kind = TYPE_VOID;
    type_env_define_type(tc->env, "whole", t_whole);
    type_env_define_type(tc->env, "fraction", t_fraction);
    type_env_define_type(tc->env, "truth", t_truth);
    type_env_define_type(tc->env, "text", t_text);
    type_env_define_type(tc->env, "void", t_void);

    /* Built-in functions */
    Type* t_list = calloc(1, sizeof(Type)); t_list->kind = TYPE_LIST; t_list->inner = t_void;
    type_env_define_func(tc->env, "print", t_void, NULL, 0);
    type_env_define_func(tc->env, "read_file", t_text, (Type*[]) { t_text }, 1);
    type_env_define_func(tc->env, "str_len", t_whole, (Type*[]) { t_text }, 1);
    type_env_define_func(tc->env, "char_at", t_text, (Type*[]) { t_text, t_whole }, 2);
    type_env_define_func(tc->env, "list_new", t_list, (Type*[]) { t_whole }, 1);
    type_env_define_func(tc->env, "list_push", t_void, (Type*[]) { t_list, t_void }, 2);
    type_env_define_func(tc->env, "list_get", t_void, (Type*[]) { t_list, t_whole }, 2);
    type_env_define_func(tc->env, "list_len", t_whole, (Type*[]) { t_list }, 1);
    type_env_define_func(tc->env, "list_free", t_void, (Type*[]) { t_list }, 1);

    return tc;
}

static void type_error(TypeChecker* tc, const char* fmt, ...) {
    tc->had_error = true;
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "Type error: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
}

static Type* resolve_type(TypeChecker* tc, Type* t) {
    if (!t) return NULL;
    if (t->kind == TYPE_CUSTOM) {
        Type* found = type_env_lookup_type_slice(tc->env, t->name);
        if (found) return found;
        type_error(tc, "Unknown type '%.*s'", (int)t->name.len, t->name.ptr);
        Type* t_void = calloc(1, sizeof(Type)); t_void->kind = TYPE_VOID;
        return t_void;
    }
    if (t->kind == TYPE_LIST) {
        t->inner = resolve_type(tc, t->inner);
    }
    return t;
}

Type* type_check_expr(TypeChecker* tc, Expr* e) {
    if (!e) return NULL;
    Type* t_void = calloc(1, sizeof(Type)); t_void->kind = TYPE_VOID;
    Type* t_whole = calloc(1, sizeof(Type)); t_whole->kind = TYPE_WHOLE;
    Type* t_fraction = calloc(1, sizeof(Type)); t_fraction->kind = TYPE_FRACTION;
    Type* t_truth = calloc(1, sizeof(Type)); t_truth->kind = TYPE_TRUTH;
    Type* t_text = calloc(1, sizeof(Type)); t_text->kind = TYPE_TEXT;

    switch (e->kind) {
        case EXPR_INT: return t_whole;
        case EXPR_FLOAT: return t_fraction;
        case EXPR_STRING: return t_text;
        case EXPR_BOOL: return t_truth;
        case EXPR_IDENT: {
            Type* t = type_env_lookup_var_slice(tc->env, e->as.lit);
            if (!t) { type_error(tc, "Undefined variable '%.*s'", (int)e->as.lit.len, e->as.lit.ptr); return t_void; }
            return t;
        }
        case EXPR_BINARY: {
            Type* left = type_check_expr(tc, e->as.binary.left);
            Type* right = type_check_expr(tc, e->as.binary.right);
            if (!type_equal(left, right)) {
                type_error(tc, "Binary op type mismatch: %s vs %s", type_kind_name(left->kind), type_kind_name(right->kind));
            }
            return left;
        }
        case EXPR_CALL: {
            if (e->as.call.callee.len == 5 && memcmp(e->as.call.callee.ptr, "print", 5) == 0) {
                for (size_t i = 0; i < e->as.call.arg_count; i++) type_check_expr(tc, e->as.call.args[i]);
                return t_void;
            }
            Type* ret_type; Type** param_types; size_t param_count;
            if (!type_env_lookup_func_slice(tc->env, e->as.call.callee, &ret_type, &param_types, &param_count)) {
                char* name = calloc(e->as.call.callee.len + 1, 1);
                memcpy(name, e->as.call.callee.ptr, e->as.call.callee.len);
                type_error(tc, "Undefined function '%s'", name);
                free(name);
                return t_void;
            }
            if (e->as.call.arg_count != param_count) {
                type_error(tc, "Function expects %zu args, got %zu", param_count, e->as.call.arg_count);
            } else {
                for (size_t i = 0; i < e->as.call.arg_count; i++) {
                    Type* arg_type = type_check_expr(tc, e->as.call.args[i]);
                    if (!type_equal(arg_type, param_types[i])) {
                        type_error(tc, "Arg %zu: expected %s, got %s", i+1, type_kind_name(param_types[i]->kind), type_kind_name(arg_type->kind));
                    }
                }
            }
            return ret_type;
        }
        case EXPR_FIELD: {
            Type* target = type_check_expr(tc, e->as.field.target);
            if (target->kind != TYPE_CUSTOM) { type_error(tc, "Field access on non-struct"); return t_void; }
            Type* t = calloc(1, sizeof(Type)); t->kind = TYPE_WHOLE;
            return t;
        }
        case EXPR_LIST: {
            Type* elem_type = NULL;
            for (size_t i = 0; i < e->as.list.count; i++) {
                Type* t = type_check_expr(tc, e->as.list.elements[i]);
                if (!elem_type) elem_type = t;
                else if (!type_equal(elem_type, t)) { type_error(tc, "List element type mismatch"); }
            }
            Type* t = calloc(1, sizeof(Type)); t->kind = TYPE_LIST; t->inner = elem_type;
            return t;
        }
    }
    return t_void;
}

void type_check_stmt(TypeChecker* tc, Stmt* s) {
    if (!s) return;
    switch (s->kind) {
        case STMT_LET: {
            Type* init_type = type_check_expr(tc, s->as.let_stmt.init);
            Type* declared_type = s->as.let_stmt.type ? resolve_type(tc, s->as.let_stmt.type) : init_type;
            if (!type_equal(declared_type, init_type)) {
                type_error(tc, "Let binding type mismatch: declared %s, got %s", type_kind_name(declared_type->kind), type_kind_name(init_type->kind));
            }
            type_env_define_var_slice(tc->env, s->as.let_stmt.name, declared_type);
            break;
        }
        case STMT_ASSIGN: {
            Type* var_type = type_env_lookup_var_slice(tc->env, s->as.assign_stmt.name);
            if (!var_type) { type_error(tc, "Assignment to undefined variable '%.*s'", (int)s->as.assign_stmt.name.len, s->as.assign_stmt.name.ptr); break; }
            Type* val_type = type_check_expr(tc, s->as.assign_stmt.value);
            if (!type_equal(var_type, val_type)) {
                type_error(tc, "Assignment type mismatch: var is %s, value is %s", type_kind_name(var_type->kind), type_kind_name(val_type->kind));
            }
            break;
        }
        case STMT_RETURN: {
            if (s->as.return_expr) type_check_expr(tc, s->as.return_expr);
            break;
        }
        case STMT_IF: {
            Type* cond = type_check_expr(tc, s->as.if_stmt.cond);
            if (cond->kind != TYPE_TRUTH) type_error(tc, "If condition must be truth, got %s", type_kind_name(cond->kind));
            TypeEnv* old = tc->env;
            tc->env = type_env_create(tc->arena, tc->env);
            type_check_block(tc, &s->as.if_stmt.then_block);
            tc->env = old;
            if (s->as.if_stmt.else_block.count > 0) {
                tc->env = type_env_create(tc->arena, tc->env);
                type_check_block(tc, &s->as.if_stmt.else_block);
                tc->env = old;
            }
            break;
        }
        case STMT_WHILE: {
            Type* cond = type_check_expr(tc, s->as.while_stmt.cond);
            if (cond->kind != TYPE_TRUTH) type_error(tc, "While condition must be truth, got %s", type_kind_name(cond->kind));
            TypeEnv* old = tc->env;
            tc->env = type_env_create(tc->arena, tc->env);
            type_check_block(tc, &s->as.while_stmt.body);
            tc->env = old;
            break;
        }
        case STMT_EXPR: type_check_expr(tc, s->as.expr); break;
    }
}

void type_check_block(TypeChecker* tc, Block* b) {
    for (size_t i = 0; i < b->count; i++) type_check_stmt(tc, b->items[i]);
}

Type* type_check_decl(TypeChecker* tc, Decl* d) {
    if (!d) return NULL;
    switch (d->kind) {
        case DECL_STRUCT: {
            Type* t = calloc(1, sizeof(Type));
            t->kind = TYPE_CUSTOM;
            t->name = d->name;
            char* key = calloc(d->name.len + 1, 1);
            memcpy(key, d->name.ptr, d->name.len);
            type_env_define_type(tc->env, key, t);
            break;
        }
        case DECL_FUNCTION: {
            Type* ret_type = d->as.func_decl.return_type ? resolve_type(tc, d->as.func_decl.return_type) : NULL;
            Type** param_types = NULL;
            if (d->as.func_decl.param_count > 0) {
                param_types = calloc(d->as.func_decl.param_count, sizeof(Type*));
                for (size_t i = 0; i < d->as.func_decl.param_count; i++) {
                    param_types[i] = resolve_type(tc, d->as.func_decl.params[i].type);
                }
            }
            char* name = calloc(d->name.len + 1, 1);
            memcpy(name, d->name.ptr, d->name.len);
            type_env_define_func(tc->env, name, ret_type, param_types, d->as.func_decl.param_count);
            TypeEnv* old = tc->env;
            tc->env = type_env_create(tc->arena, tc->env);
            for (size_t i = 0; i < d->as.func_decl.param_count; i++) {
                type_env_define_var_slice(tc->env, d->as.func_decl.params[i].name, param_types[i]);
            }
            type_check_block(tc, &d->as.func_decl.body);
            tc->env = old;
            /* name is stored in env, don't free */
            break;
        }
    }
    return NULL;
}

bool type_check_program(TypeChecker* tc, Program* prog) {
    for (size_t i = 0; i < prog->count; i++) type_check_decl(tc, prog->decls[i]);
    return !tc->had_error;
}