// src/parser.c
#include "parser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    Arena* arena;
    TokenList* tokens;
    size_t pos;
} Parser;

static Token peek(Parser* p) {
    if (p->pos >= p->tokens->count) {
        return (Token){ TOK_EOF, { "", 0 }, 0 };
    }
    return p->tokens->items[p->pos];
}

static Token peek_next(Parser* p) {
    if (p->pos + 1 >= p->tokens->count) {
        return (Token){ TOK_EOF, { "", 0 }, 0 };
    }
    return p->tokens->items[p->pos + 1];
}

static Token advance(Parser* p) {
    Token t = peek(p);
    if (t.kind != TOK_EOF && p->pos < p->tokens->count) {
        p->pos++;
    }
    return t;
}

static bool check(Parser* p, TokenKind kind) {
    return peek(p).kind == kind;
}

static bool match(Parser* p, TokenKind kind) {
    if (check(p, kind)) {
        advance(p);
        return true;
    }
    return false;
}

static Token expect(Parser* p, TokenKind kind, const char* msg) {
    if (check(p, kind)) return advance(p);
    Token t = peek(p);
    fprintf(stderr, "Parse error on line %d: %s (got '%.*s')\n",
            t.line, msg, (int)t.text.len, t.text.ptr);
    exit(1);
}

static Type* parse_type(Parser* p) {
    Type* t = (Type*)arena_alloc(p->arena, sizeof(Type));
    memset(t, 0, sizeof(Type));

    if (match(p, TOK_TYPE_WHOLE)) {
        t->kind = TYPE_WHOLE;
    } else if (match(p, TOK_TYPE_FRACTION)) {
        t->kind = TYPE_FRACTION;
    } else if (match(p, TOK_TYPE_TRUTH)) {
        t->kind = TYPE_TRUTH;
    } else if (match(p, TOK_TYPE_TEXT)) {
        t->kind = TYPE_TEXT;
    } else if (match(p, TOK_LIST)) {
        expect(p, TOK_OF, "Expected 'of' after 'list'");
        t->kind = TYPE_LIST;
        t->inner = parse_type(p);
    } else if (check(p, TOK_IDENT)) {
        Token ident = advance(p);
        t->kind = TYPE_CUSTOM;
        t->name = ident.text;
    } else {
        Token err = peek(p);
        fprintf(stderr, "Parse error on line %d: expected type name\n", err.line);
        exit(1);
    }
    return t;
}

static Expr* parse_expr(Parser* p);

static Expr* parse_primary(Parser* p) {
    Expr* e = (Expr*)arena_alloc(p->arena, sizeof(Expr));
    memset(e, 0, sizeof(Expr));

    if (check(p, TOK_NUMBER)) {
        e->kind = EXPR_INT;
        e->as.lit = advance(p).text;
    } else if (check(p, TOK_FLOAT)) {
        e->kind = EXPR_FLOAT;
        e->as.lit = advance(p).text;
    } else if (check(p, TOK_STRING)) {
        e->kind = EXPR_STRING;
        e->as.lit = advance(p).text;
    } else if (match(p, TOK_TRUE)) {
        e->kind = EXPR_BOOL;
        e->as.bool_val = true;
    } else if (match(p, TOK_FALSE)) {
        e->kind = EXPR_BOOL;
        e->as.bool_val = false;
    } else if (check(p, TOK_IDENT)) {
        Token ident = advance(p);
        if (match(p, TOK_LPAREN)) {
            e->kind = EXPR_CALL;
            e->as.call.callee = ident.text;
            Expr* args_buf[64];
            size_t count = 0;
            if (!check(p, TOK_RPAREN)) {
                do {
                    if (count >= 64) {
                        fprintf(stderr, "Parse error on line %d: too many call arguments\n", peek(p).line);
                        exit(1);
                    }
                    args_buf[count++] = parse_expr(p);
                } while (match(p, TOK_COMMA));
            }
            expect(p, TOK_RPAREN, "Expected ')' after arguments");
            e->as.call.arg_count = count;
            if (count > 0) {
                e->as.call.args = (Expr**)arena_alloc(p->arena, count * sizeof(Expr*));
                memcpy(e->as.call.args, args_buf, count * sizeof(Expr*));
            }
        } else {
            e->kind = EXPR_IDENT;
            e->as.lit = ident.text;
        }
    } else if (match(p, TOK_LPAREN)) {
        e = parse_expr(p);
        expect(p, TOK_RPAREN, "Expected ')' after expression");
    } else if (match(p, TOK_LBRACKET)) {
        e->kind = EXPR_LIST;
        Expr* elems_buf[64];
        size_t count = 0;
        if (!check(p, TOK_RBRACKET)) {
            do {
                if (count >= 64) {
                    fprintf(stderr, "Parse error on line %d: too many list elements\n", peek(p).line);
                    exit(1);
                }
                elems_buf[count++] = parse_expr(p);
            } while (match(p, TOK_COMMA));
        }
        expect(p, TOK_RBRACKET, "Expected ']' after list elements");
        e->as.list.count = count;
        if (count > 0) {
            e->as.list.elements = (Expr**)arena_alloc(p->arena, count * sizeof(Expr*));
            memcpy(e->as.list.elements, elems_buf, count * sizeof(Expr*));
        }
    } else {
        Token err = peek(p);
        fprintf(stderr, "Parse error on line %d: unexpected token '%.*s' in expression\n",
                err.line, (int)err.text.len, err.text.ptr);
        exit(1);
    }

    while (match(p, TOK_DOT)) {
        Token field = expect(p, TOK_IDENT, "Expected field name after '.'");
        Expr* access = (Expr*)arena_alloc(p->arena, sizeof(Expr));
        memset(access, 0, sizeof(Expr));
        access->kind = EXPR_FIELD;
        access->as.field.target = e;
        access->as.field.field = field.text;
        e = access;
    }
    return e;
}

static Expr* parse_mul(Parser* p) {
    Expr* left = parse_primary(p);
    while (check(p, TOK_STAR) || check(p, TOK_SLASH)) {
        TokenKind op = advance(p).kind;
        Expr* right = parse_primary(p);
        Expr* bin = (Expr*)arena_alloc(p->arena, sizeof(Expr));
        memset(bin, 0, sizeof(Expr));
        bin->kind = EXPR_BINARY;
        bin->as.binary.op = op;
        bin->as.binary.left = left;
        bin->as.binary.right = right;
        left = bin;
    }
    return left;
}

static Expr* parse_add(Parser* p) {
    Expr* left = parse_mul(p);
    while (check(p, TOK_PLUS) || check(p, TOK_MINUS)) {
        TokenKind op = advance(p).kind;
        Expr* right = parse_mul(p);
        Expr* bin = (Expr*)arena_alloc(p->arena, sizeof(Expr));
        memset(bin, 0, sizeof(Expr));
        bin->kind = EXPR_BINARY;
        bin->as.binary.op = op;
        bin->as.binary.left = left;
        bin->as.binary.right = right;
        left = bin;
    }
    return left;
}

static Expr* parse_expr(Parser* p) {
    Expr* left = parse_add(p);
    while (check(p, TOK_EQ) || check(p, TOK_NEQ) ||
           check(p, TOK_LT) || check(p, TOK_GT) ||
           check(p, TOK_LTE) || check(p, TOK_GTE)) {
        TokenKind op = advance(p).kind;
        Expr* right = parse_add(p);
        Expr* bin = (Expr*)arena_alloc(p->arena, sizeof(Expr));
        memset(bin, 0, sizeof(Expr));
        bin->kind = EXPR_BINARY;
        bin->as.binary.op = op;
        bin->as.binary.left = left;
        bin->as.binary.right = right;
        left = bin;
    }
    return left;
}

static Stmt* parse_stmt(Parser* p);

static Block parse_block(Parser* p) {
    expect(p, TOK_LBRACE, "Expected '{'");
    Block b = { NULL, 0, 0 };
    Stmt* buf[512];
    while (!check(p, TOK_RBRACE) && !check(p, TOK_EOF)) {
        if (b.count >= 512) {
            fprintf(stderr, "Parse error on line %d: block exceeds 512 statements\n", peek(p).line);
            exit(1);
        }
        buf[b.count++] = parse_stmt(p);
    }
    expect(p, TOK_RBRACE, "Expected '}'");
    if (b.count > 0) {
        b.items = (Stmt**)arena_alloc(p->arena, b.count * sizeof(Stmt*));
        memcpy(b.items, buf, b.count * sizeof(Stmt*));
        b.capacity = b.count;
    }
    return b;
}

static Stmt* parse_stmt(Parser* p) {
    Stmt* s = (Stmt*)arena_alloc(p->arena, sizeof(Stmt));
    memset(s, 0, sizeof(Stmt));

    if (match(p, TOK_LET)) {
        Token name = expect(p, TOK_IDENT, "Expected variable name after 'let'");
        Type* ty = NULL;
        if (match(p, TOK_COLON)) {
            ty = parse_type(p);
        }
        expect(p, TOK_ASSIGN, "Expected '=' in let binding");
        Expr* init = parse_expr(p);
        match(p, TOK_SEMICOLON);
        s->kind = STMT_LET;
        s->as.let_stmt.name = name.text;
        s->as.let_stmt.type = ty;
        s->as.let_stmt.init = init;
    } else if (match(p, TOK_RETURN)) {
        s->kind = STMT_RETURN;
        if (!check(p, TOK_RBRACE) && !check(p, TOK_SEMICOLON)) {
            s->as.return_expr = parse_expr(p);
        }
        match(p, TOK_SEMICOLON);
    } else if (match(p, TOK_IF)) {
        s->kind = STMT_IF;
        s->as.if_stmt.cond = parse_expr(p);
        s->as.if_stmt.then_block = parse_block(p);
        if (match(p, TOK_ELSE)) {
            s->as.if_stmt.else_block = parse_block(p);
        }
    } else if (match(p, TOK_WHILE)) {
        s->kind = STMT_WHILE;
        s->as.while_stmt.cond = parse_expr(p);
        s->as.while_stmt.body = parse_block(p);
    } else if (check(p, TOK_IDENT) && peek_next(p).kind == TOK_ASSIGN) {
        Token name = advance(p);
        advance(p); // '='
        s->kind = STMT_ASSIGN;
        s->as.assign_stmt.name = name.text;
        s->as.assign_stmt.value = parse_expr(p);
        match(p, TOK_SEMICOLON);
    } else {
        s->kind = STMT_EXPR;
        s->as.expr = parse_expr(p);
        match(p, TOK_SEMICOLON);
    }
    return s;
}

static Decl* parse_decl(Parser* p) {
    expect(p, TOK_MAKE, "Expected 'make' at top-level declaration");
    Decl* d = (Decl*)arena_alloc(p->arena, sizeof(Decl));
    memset(d, 0, sizeof(Decl));

    if (match(p, TOK_STRUCT)) {
        Token name = expect(p, TOK_IDENT, "Expected struct name");
        d->kind = DECL_STRUCT;
        d->name = name.text;
        expect(p, TOK_LBRACE, "Expected '{' after struct name");
        Field fields_buf[128];
        size_t count = 0;
        while (!check(p, TOK_RBRACE) && !check(p, TOK_EOF)) {
            if (count >= 128) {
                fprintf(stderr, "Parse error on line %d: too many struct fields\n", peek(p).line);
                exit(1);
            }
            Token fname = expect(p, TOK_IDENT, "Expected field name");
            expect(p, TOK_COLON, "Expected ':' after field name");
            Type* ftype = parse_type(p);
            match(p, TOK_COMMA);
            fields_buf[count++] = (Field){ fname.text, ftype };
        }
        expect(p, TOK_RBRACE, "Expected '}' after struct fields");
        d->as.struct_decl.field_count = count;
        if (count > 0) {
            d->as.struct_decl.fields = (Field*)arena_alloc(p->arena, count * sizeof(Field));
            memcpy(d->as.struct_decl.fields, fields_buf, count * sizeof(Field));
        }
    } else if (match(p, TOK_FUNCTION)) {
        Token name = expect(p, TOK_IDENT, "Expected function name");
        d->kind = DECL_FUNCTION;
        d->name = name.text;
        expect(p, TOK_LPAREN, "Expected '(' after function name");
        Field params_buf[64];
        size_t count = 0;
        if (!check(p, TOK_RPAREN)) {
            do {
                if (count >= 64) {
                    fprintf(stderr, "Parse error on line %d: too many function parameters\n", peek(p).line);
                    exit(1);
                }
                Token pname = expect(p, TOK_IDENT, "Expected parameter name");
                expect(p, TOK_COLON, "Expected ':' after parameter name");
                Type* ptype = parse_type(p);
                params_buf[count++] = (Field){ pname.text, ptype };
            } while (match(p, TOK_COMMA));
        }
        expect(p, TOK_RPAREN, "Expected ')' after parameters");
        d->as.func_decl.param_count = count;
        if (count > 0) {
            d->as.func_decl.params = (Field*)arena_alloc(p->arena, count * sizeof(Field));
            memcpy(d->as.func_decl.params, params_buf, count * sizeof(Field));
        }

        if (match(p, TOK_ARROW)) {
            d->as.func_decl.return_type = parse_type(p);
        } else {
            Type* void_ty = (Type*)arena_alloc(p->arena, sizeof(Type));
            memset(void_ty, 0, sizeof(Type));
            void_ty->kind = TYPE_VOID;
            d->as.func_decl.return_type = void_ty;
        }
        d->as.func_decl.body = parse_block(p);
    } else {
        Token err = peek(p);
        fprintf(stderr, "Parse error on line %d: expected 'function' or 'struct' after 'make'\n", err.line);
        exit(1);
    }
    return d;
}

Program* parse_program(Arena* arena, TokenList* tokens) {
    Parser p = { arena, tokens, 0 };
    Program* prog = (Program*)arena_alloc(arena, sizeof(Program));
    memset(prog, 0, sizeof(Program));
    Decl* buf[512];
    while (!check(&p, TOK_EOF)) {
        if (prog->count >= 512) {
            fprintf(stderr, "Parse error on line %d: too many top-level declarations\n", peek(&p).line);
            exit(1);
        }
        buf[prog->count++] = parse_decl(&p);
    }
    if (prog->count > 0) {
        prog->decls = (Decl**)arena_alloc(arena, prog->count * sizeof(Decl*));
        memcpy(prog->decls, buf, prog->count * sizeof(Decl*));
        prog->capacity = prog->count;
    }
    return prog;
}