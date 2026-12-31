#ifndef CODEGEN_H
#define CODEGEN_H

#include <stdio.h>
#include "ast.h"

void codegen_program(const Program* prog, FILE* out);

#endif
