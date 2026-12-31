#ifndef PARSER_H
#define PARSER_H

#include "arena.h"
#include "lexer.h"
#include "ast.h"

Program* parse_program(Arena* arena, TokenList* tokens);

#endif
