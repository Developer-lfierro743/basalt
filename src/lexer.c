// src/lexer.c
#include "lexer.h"
#include <ctype.h>
#include <string.h>
#include <stdio.h>

static void token_list_push(Arena* arena, TokenList* list, Token tok) {
    if (list->count >= list->capacity) {
        size_t new_cap = list->capacity == 0 ? 256 : list->capacity * 2;
        Token* new_items = (Token*)arena_alloc(arena, new_cap * sizeof(Token));
        if (list->count > 0) {
            memcpy(new_items, list->items, list->count * sizeof(Token));
        }
        list->items = new_items;
        list->capacity = new_cap;
    }
    list->items[list->count++] = tok;
}

static TokenKind check_keyword(const char* ptr, size_t len) {
    if (len == 2 && memcmp(ptr, "if", 2) == 0) return TOK_IF;
    if (len == 2 && memcmp(ptr, "of", 2) == 0) return TOK_OF;
    if (len == 3 && memcmp(ptr, "let", 3) == 0) return TOK_LET;
    if (len == 4 && memcmp(ptr, "make", 4) == 0) return TOK_MAKE;
    if (len == 4 && memcmp(ptr, "else", 4) == 0) return TOK_ELSE;
    if (len == 4 && memcmp(ptr, "list", 4) == 0) return TOK_LIST;
    if (len == 4 && memcmp(ptr, "text", 4) == 0) return TOK_TYPE_TEXT;
    if (len == 4 && memcmp(ptr, "true", 4) == 0) return TOK_TRUE;
    if (len == 5 && memcmp(ptr, "while", 5) == 0) return TOK_WHILE;
    if (len == 5 && memcmp(ptr, "whole", 5) == 0) return TOK_TYPE_WHOLE;
    if (len == 5 && memcmp(ptr, "truth", 5) == 0) return TOK_TYPE_TRUTH;
    if (len == 5 && memcmp(ptr, "false", 5) == 0) return TOK_FALSE;
    if (len == 6 && memcmp(ptr, "struct", 6) == 0) return TOK_STRUCT;
    if (len == 6 && memcmp(ptr, "return", 6) == 0) return TOK_RETURN;
    if (len == 8 && memcmp(ptr, "function", 8) == 0) return TOK_FUNCTION;
    if (len == 8 && memcmp(ptr, "fraction", 8) == 0) return TOK_TYPE_FRACTION;
    return TOK_IDENT;
}

TokenList lex_all(Arena* arena, const char* src) {
    TokenList list = { NULL, 0, 0 };
    size_t i = 0;
    int line = 1;

    while (src[i] != '\0') {
        char c = src[i];

        if (c == ' ' || c == '\t' || c == '\r') {
            i++;
            continue;
        }
        if (c == '\n') {
            line++;
            i++;
            continue;
        }

        if (c == '/' && src[i + 1] == '/') {
            while (src[i] != '\0' && src[i] != '\n') i++;
            continue;
        }

        if (isalpha((unsigned char)c) || c == '_') {
            size_t start = i;
            while (isalnum((unsigned char)src[i]) || src[i] == '_') i++;
            size_t len = i - start;
            TokenKind kind = check_keyword(src + start, len);
            token_list_push(arena, &list, (Token){ kind, { src + start, len }, line });
            continue;
        }

        if (isdigit((unsigned char)c)) {
            size_t start = i;
            bool is_float = false;
            while (isdigit((unsigned char)src[i])) i++;
            if (src[i] == '.' && isdigit((unsigned char)src[i + 1])) {
                is_float = true;
                i++;
                while (isdigit((unsigned char)src[i])) i++;
            }
            token_list_push(arena, &list, (Token){
                is_float ? TOK_FLOAT : TOK_NUMBER,
                { src + start, i - start },
                line
            });
            continue;
        }

        if (c == '"') {
            i++;
            size_t start = i;
            while (src[i] != '\0' && src[i] != '"') {
                if (src[i] == '\\' && src[i + 1] != '\0') i++;
                if (src[i] == '\n') line++;
                i++;
            }
            size_t len = i - start;
            if (src[i] == '"') i++;
            token_list_push(arena, &list, (Token){ TOK_STRING, { src + start, len }, line });
            continue;
        }

        if (c == '-' && src[i + 1] == '>') {
            token_list_push(arena, &list, (Token){ TOK_ARROW, { src + i, 2 }, line });
            i += 2;
            continue;
        }
        if (c == '=' && src[i + 1] == '=') {
            token_list_push(arena, &list, (Token){ TOK_EQ, { src + i, 2 }, line });
            i += 2;
            continue;
        }
        if (c == '!' && src[i + 1] == '=') {
            token_list_push(arena, &list, (Token){ TOK_NEQ, { src + i, 2 }, line });
            i += 2;
            continue;
        }
        if (c == '<' && src[i + 1] == '=') {
            token_list_push(arena, &list, (Token){ TOK_LTE, { src + i, 2 }, line });
            i += 2;
            continue;
        }
        if (c == '>' && src[i + 1] == '=') {
            token_list_push(arena, &list, (Token){ TOK_GTE, { src + i, 2 }, line });
            i += 2;
            continue;
        }

        TokenKind single = TOK_EOF;
        switch (c) {
            case '(': single = TOK_LPAREN; break;
            case ')': single = TOK_RPAREN; break;
            case '{': single = TOK_LBRACE; break;
            case '}': single = TOK_RBRACE; break;
            case '[': single = TOK_LBRACKET; break;
            case ']': single = TOK_RBRACKET; break;
            case ':': single = TOK_COLON; break;
            case ',': single = TOK_COMMA; break;
            case '.': single = TOK_DOT; break;
            case ';': single = TOK_SEMICOLON; break;
            case '=': single = TOK_ASSIGN; break;
            case '+': single = TOK_PLUS; break;
            case '-': single = TOK_MINUS; break;
            case '*': single = TOK_STAR; break;
            case '/': single = TOK_SLASH; break;
            case '<': single = TOK_LT; break;
            case '>': single = TOK_GT; break;
            default:
                fprintf(stderr, "Lexer error on line %d: unexpected character '%c'\n", line, c);
                exit(1);
        }
        token_list_push(arena, &list, (Token){ single, { src + i, 1 }, line });
        i++;
    }

    token_list_push(arena, &list, (Token){ TOK_EOF, { src + i, 0 }, line });
    return list;
}

const char* token_kind_name(TokenKind kind) {
    switch (kind) {
        case TOK_EOF: return "EOF";
        case TOK_MAKE: return "MAKE";
        case TOK_FUNCTION: return "FUNCTION";
        case TOK_STRUCT: return "STRUCT";
        case TOK_LET: return "LET";
        case TOK_IF: return "IF";
        case TOK_ELSE: return "ELSE";
        case TOK_WHILE: return "WHILE";
        case TOK_RETURN: return "RETURN";
        case TOK_LIST: return "LIST";
        case TOK_OF: return "OF";
        case TOK_TYPE_WHOLE: return "TYPE_WHOLE";
        case TOK_TYPE_FRACTION: return "TYPE_FRACTION";
        case TOK_TYPE_TRUTH: return "TYPE_TRUTH";
        case TOK_TYPE_TEXT: return "TYPE_TEXT";
        case TOK_IDENT: return "IDENT";
        case TOK_NUMBER: return "NUMBER";
        case TOK_FLOAT: return "FLOAT";
        case TOK_STRING: return "STRING";
        case TOK_TRUE: return "TRUE";
        case TOK_FALSE: return "FALSE";
        case TOK_ARROW: return "ARROW";
        default: return "SYMBOL";
    }
}
