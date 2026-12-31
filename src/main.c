// src/main.c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "arena.h"
#include "lexer.h"
#include "parser.h"
#include "codegen.h"
#include "typecheck.h"

static void print_usage(void) {
    fprintf(stderr, "Usage: basaltc <file.basalt> [-o output.c]\n");
}

int main(int argc, char** argv) {
    const char* input_path = NULL;
    const char* output_path = "out.c";

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-o") == 0) {
            if (i + 1 >= argc) {
                print_usage();
                return 1;
            }
            output_path = argv[++i];
        } else if (argv[i][0] == '-') {
            print_usage();
            return 1;
        } else if (!input_path) {
            input_path = argv[i];
        } else {
            print_usage();
            return 1;
        }
    }

    if (!input_path) {
        print_usage();
        return 1;
    }

    FILE* f = fopen(input_path, "rb");
    if (!f) {
        perror("Failed to open input file");
        return 1;
    }

    if (fseek(f, 0, SEEK_END) != 0) {
        perror("Failed to seek input file");
        fclose(f);
        return 1;
    }
    long len = ftell(f);
    if (len < 0) {
        perror("Failed to determine file size");
        fclose(f);
        return 1;
    }
    rewind(f);

    char* source = (char*)malloc((size_t)len + 1);
    if (!source) {
        fprintf(stderr, "Fatal: Failed to allocate source buffer\n");
        fclose(f);
        return 1;
    }

    size_t read_bytes = fread(source, 1, (size_t)len, f);
    fclose(f);
    source[read_bytes] = '\0';

    Arena arena = arena_create(1024 * 1024 * 4);
    TokenList tokens = lex_all(&arena, source);
    Program* prog = parse_program(&arena, &tokens);

    TypeChecker* tc = type_checker_create(&arena);
    if (!type_check_program(tc, prog)) {
        fprintf(stderr, "Type checking failed\n");
        free(source);
        free(arena.base);
        return 1;
    }

    FILE* out = fopen(output_path, "wb");
    if (!out) {
        perror("Failed to open output file");
        free(source);
        free(arena.base);
        return 1;
    }

    codegen_program(prog, out);
    fclose(out);

    free(source);
    free(arena.base);
    return 0;
}