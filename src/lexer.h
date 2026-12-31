// src/lexer.h
#ifndef LEXER_H
#define LEXER_H

#include <stddef.h>
#include <stdbool.h>
#include "arena.h"

typedef struct {
    const char* ptr;
    size_t len;
} StrSlice;

typedef enum {
    TOK_EOF = 0,
    // Keywords
    TOK_MAKE, TOK_FUNCTION, TOK_STRUCT,
    TOK_LET, TOK_IF, TOK_ELSE, TOK_WHILE, TOK_RETURN,
    TOK_LIST, TOK_OF,
    // Types
    TOK_TYPE_WHOLE, TOK_TYPE_FRACTION, TOK_TYPE_TRUTH, TOK_TYPE_TEXT,
    // Literals & Identifiers
    TOK_IDENT, TOK_NUMBER, TOK_FLOAT, TOK_STRING, TOK_TRUE, TOK_FALSE,
    // Symbols & Operators
    TOK_ARROW,      // ->
    TOK_LPAREN, TOK_RPAREN, TOK_LBRACE, TOK_RBRACE, TOK_LBRACKET, TOK_RBRACKET,
    TOK_COLON, TOK_COMMA, TOK_DOT, TOK_SEMICOLON,
    TOK_ASSIGN,     // =
    TOK_PLUS, TOK_MINUS, TOK_STAR, TOK_SLASH,
    TOK_EQ, TOK_NEQ, TOK_LT, TOK_GT, TOK_LTE, TOK_GTE
} TokenKind;

typedef struct {
    TokenKind kind;
    StrSlice text;
    int line;
} Token;

typedef struct {
    Token* items;
    size_t count;
    size_t capacity;
} TokenList;

TokenList lex_all(Arena* arena, const char* src);
const char* token_kind_name(TokenKind kind);

#endif
