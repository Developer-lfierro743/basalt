#ifndef AST_H
#define AST_H

#include <stddef.h>
#include <stdbool.h>
#include "arena.h"
#include "lexer.h"

typedef enum {
    TYPE_WHOLE,
    TYPE_FRACTION,
    TYPE_TRUTH,
    TYPE_TEXT,
    TYPE_LIST,
    TYPE_CUSTOM,
    TYPE_VOID
} TypeKind;

typedef struct Type {
    TypeKind kind;
    struct Type* inner; // for TYPE_LIST
    StrSlice name;      // for TYPE_CUSTOM
} Type;

typedef struct Expr Expr;
typedef struct Stmt Stmt;

typedef enum {
    EXPR_INT,
    EXPR_FLOAT,
    EXPR_STRING,
    EXPR_BOOL,
    EXPR_IDENT,
    EXPR_BINARY,
    EXPR_CALL,
    EXPR_FIELD,
    EXPR_LIST
} ExprKind;

struct Expr {
    ExprKind kind;
    union {
        StrSlice lit;        // EXPR_INT, EXPR_FLOAT, EXPR_STRING, EXPR_IDENT
        bool bool_val;       // EXPR_BOOL
        struct {
            TokenKind op;
            Expr* left;
            Expr* right;
        } binary;            // EXPR_BINARY
        struct {
            StrSlice callee;
            Expr** args;
            size_t arg_count;
        } call;              // EXPR_CALL
        struct {
            Expr* target;
            StrSlice field;
        } field;             // EXPR_FIELD
        struct {
            Expr** elements;
            size_t count;
        } list;              // EXPR_LIST
    } as;
};

typedef enum {
    STMT_LET,
    STMT_ASSIGN,
    STMT_RETURN,
    STMT_IF,
    STMT_WHILE,
    STMT_EXPR
} StmtKind;

typedef struct {
    Stmt** items;
    size_t count;
    size_t capacity;
} Block;

struct Stmt {
    StmtKind kind;
    union {
        struct {
            StrSlice name;
            Type* type;
            Expr* init;
        } let_stmt;
        struct {
            StrSlice name;
            Expr* value;
        } assign_stmt;
        Expr* return_expr;
        struct {
            Expr* cond;
            Block then_block;
            Block else_block;
        } if_stmt;
        struct {
            Expr* cond;
            Block body;
        } while_stmt;
        Expr* expr;
    } as;
};

typedef struct {
    StrSlice name;
    Type* type;
} Field;

typedef enum {
    DECL_STRUCT,
    DECL_FUNCTION
} DeclKind;

typedef struct {
    DeclKind kind;
    StrSlice name;
    union {
        struct {
            Field* fields;
            size_t field_count;
        } struct_decl;
        struct {
            Field* params;
            size_t param_count;
            Type* return_type;
            Block body;
        } func_decl;
    } as;
} Decl;

typedef struct {
    Decl** decls;
    size_t count;
    size_t capacity;
} Program;

#endif
