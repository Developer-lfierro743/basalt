#ifndef TYPECHECK_H
#define TYPECHECK_H

#include "ast.h"
#include "arena.h"

typedef struct TypeEnv TypeEnv;

typedef struct FuncSig {
    Type* return_type;
    Type** param_types;
    size_t param_count;
} FuncSig;

struct TypeEnv {
    TypeEnv* parent;
    const char** type_keys;
    Type** type_values;
    size_t type_count;
    size_t type_capacity;
    const char** var_keys;
    Type** var_values;
    size_t var_count;
    size_t var_capacity;
    const char** func_keys;
    FuncSig** func_values;
    size_t func_count;
    size_t func_capacity;
};

TypeEnv* type_env_create(Arena* arena, TypeEnv* parent);
void type_env_define_type(TypeEnv* env, const char* name, Type* type);
Type* type_env_lookup_type(TypeEnv* env, const char* name);
void type_env_define_var(TypeEnv* env, const char* name, Type* type);
Type* type_env_lookup_var(TypeEnv* env, const char* name);
void type_env_define_func(TypeEnv* env, const char* name, Type* return_type, Type** param_types, size_t param_count);
bool type_env_lookup_func(TypeEnv* env, const char* name, Type** out_return_type, Type*** out_param_types, size_t* out_param_count);

typedef struct {
    TypeEnv* env;
    Arena* arena;
    bool had_error;
} TypeChecker;

TypeChecker* type_checker_create(Arena* arena);
bool type_check_program(TypeChecker* tc, Program* prog);
Type* type_check_expr(TypeChecker* tc, Expr* e);
void type_check_stmt(TypeChecker* tc, Stmt* s);
void type_check_block(TypeChecker* tc, Block* b);
Type* type_check_decl(TypeChecker* tc, Decl* d);

#endif