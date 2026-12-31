#include "codegen.h"
#include <string.h>

static void emit_slice(FILE* out, StrSlice s);
static void emit_type(FILE* out, const Type* t);
static const char* binop_to_c(TokenKind op);
static void emit_expr(FILE* out, const Expr* e);
static void emit_block(FILE* out, const Block* b, int indent, bool is_function_body, bool is_main_func, bool* emitted_return);
static void emit_indent(FILE* out, int indent);
static void emit_stmt(FILE* out, const Stmt* s, int indent, bool is_function_body, bool* emitted_return);
static void emit_func_decl(FILE* out, const Decl* d);
static void emit_func_def(FILE* out, const Decl* d);
static void emit_decl(FILE* out, const Decl* d);
void codegen_program(const Program* prog, FILE* out);

static bool is_main(const StrSlice* name) {
    return name->len == 4 && memcmp(name->ptr, "main", 4) == 0;
}

static void emit_slice(FILE* out, StrSlice s) {
    if (s.ptr && s.len > 0) fwrite(s.ptr, 1, s.len, out);
}

static void emit_type(FILE* out, const Type* t) {
    if (!t) { fputs("void", out); return; }
    switch (t->kind) {
        case TYPE_WHOLE:    fputs("long long", out); break;
        case TYPE_FRACTION: fputs("double", out); break;
        case TYPE_TRUTH:    fputs("bool", out); break;
        case TYPE_TEXT:     fputs("const char*", out); break;
        case TYPE_VOID:     fputs("void", out); break;
        case TYPE_CUSTOM:
            if (t->name.len == 4 && memcmp(t->name.ptr, "void", 4) == 0) {
                fputs("void", out);
            } else {
                fputs("bsl_", out); emit_slice(out, t->name);
            }
            break;
        case TYPE_LIST: fputs("void*", out); break;
    }
}

static const char* binop_to_c(TokenKind op) {
    switch (op) {
        case TOK_PLUS:  return "+"; case TOK_MINUS: return "-";
        case TOK_STAR:  return "*"; case TOK_SLASH: return "/";
        case TOK_EQ:    return "=="; case TOK_NEQ: return "!=";
        case TOK_LT:    return "<"; case TOK_GT: return ">";
        case TOK_LTE:   return "<="; case TOK_GTE: return ">=";
        default: return "/*op*/";
    }
}

static void emit_expr(FILE* out, const Expr* e) {
    if (!e) return;
    switch (e->kind) {
        case EXPR_INT: case EXPR_FLOAT: emit_slice(out, e->as.lit); break;
        case EXPR_STRING: fputc('"', out); for (size_t i = 0; i < e->as.lit.len; i++) { char c = e->as.lit.ptr[i]; if (c == '"' || c == '\\') { fputc('\\', out); fputc(c, out); } else if (c == '\n') { fputs("\\n", out); } else if (c == '\r') { fputs("\\r", out); } else if (c == '\t') { fputs("\\t", out); } else { fputc(c, out); } } fputc('"', out); break;
        case EXPR_BOOL: fputs(e->as.bool_val ? "true" : "false", out); break;
        case EXPR_IDENT: fputs("bsl_", out); emit_slice(out, e->as.lit); break;
        case EXPR_FIELD: fputc('(', out); emit_expr(out, e->as.field.target); fputs(").", out); emit_slice(out, e->as.field.field); break;
        case EXPR_BINARY: fputc('(', out); emit_expr(out, e->as.binary.left); fputc(' ', out); fputs(binop_to_c(e->as.binary.op), out); fputc(' ', out); emit_expr(out, e->as.binary.right); fputc(')', out); break;
        case EXPR_LIST: fputs("(void*)0", out); break;
        case EXPR_CALL: {
            if (e->as.call.callee.len == 5 && memcmp(e->as.call.callee.ptr, "print", 5) == 0) {
                if (e->as.call.arg_count == 1) {
                    Expr* arg = e->as.call.args[0];
                    switch (arg->kind) {
                        case EXPR_INT: case EXPR_FLOAT: case EXPR_BINARY: fputs("bsl_print_long_long(", out); emit_expr(out, arg); fputs(")", out); break;
                        case EXPR_STRING: fputs("bsl_print(", out); emit_expr(out, arg); fputs(")", out); break;
                        case EXPR_BOOL: fputs("bsl_print(", out); if (arg->as.bool_val) { fputs("true", out); } else { fputs("false", out); } fputs(")", out); break;
                        case EXPR_IDENT: fputs("bsl_print_long_long(", out); fputs("bsl_", out); emit_slice(out, arg->as.lit); fputs(")", out); break;
                        default: fputs("bsl_print(", out); emit_expr(out, arg); fputs(")", out); break;
                    }
                } else {
                    fputs("bsl_print(", out);
                    for (size_t i = 0; i < e->as.call.arg_count; i++) {
                        if (i > 0) fputs(", ", out);
                        emit_expr(out, e->as.call.args[i]);
                    }
                    fputs(")", out);
                }
                return;
            } else if (e->as.call.callee.len == 9 && memcmp(e->as.call.callee.ptr, "read_file", 9) == 0) {
                fputs("bsl_read_file(", out); for (size_t i = 0; i < e->as.call.arg_count; i++) { if (i > 0) fputs(", ", out); emit_expr(out, e->as.call.args[i]); } fputs(")", out);
                return;
            } else if (e->as.call.callee.len == 7 && memcmp(e->as.call.callee.ptr, "str_len", 7) == 0) {
                fputs("bsl_str_len(", out); for (size_t i = 0; i < e->as.call.arg_count; i++) { if (i > 0) fputs(", ", out); emit_expr(out, e->as.call.args[i]); } fputs(")", out);
                return;
            } else if (e->as.call.callee.len == 7 && memcmp(e->as.call.callee.ptr, "char_at", 7) == 0) {
                fputs("bsl_char_at(", out); for (size_t i = 0; i < e->as.call.arg_count; i++) { if (i > 0) fputs(", ", out); emit_expr(out, e->as.call.args[i]); } fputs(")", out);
                return;
            } else {
                fputs("bsl_fn_", out); emit_slice(out, e->as.call.callee); fputc('(', out);
            }
            for (size_t i = 0; i < e->as.call.arg_count; i++) { if (i > 0) fputs(", ", out); emit_expr(out, e->as.call.args[i]); }
            fputc(')', out);
            break;
        }
        default: break;
    }
}

static void emit_indent(FILE* out, int indent) {
    for (int i = 0; i < indent; i++) fputs("    ", out);
}

static void emit_stmt(FILE* out, const Stmt* s, int indent, bool is_function_body, bool* emitted_return) {
    if (!s) return;
    if (*emitted_return) return;

    emit_indent(out, indent);
    switch (s->kind) {
        case STMT_LET: {
            if (s->as.let_stmt.type) emit_type(out, s->as.let_stmt.type); else fputs("long long", out);
            fputs(" bsl_", out); emit_slice(out, s->as.let_stmt.name);
            if (s->as.let_stmt.init && s->as.let_stmt.init->kind == EXPR_LIST) {
                /* Special handling for list literals: emit as multi-statement */
                fputs(" = bsl_list_new(", out);
                fprintf(out, "%zu", s->as.let_stmt.init->as.list.count);
                fputs(");\n", out);
                for (size_t i = 0; i < s->as.let_stmt.init->as.list.count; i++) {
                    emit_indent(out, indent);
                    fputs("bsl_list_push(bsl_", out);
                    emit_slice(out, s->as.let_stmt.name);
                    fputs(", ", out);
                    emit_expr(out, s->as.let_stmt.init->as.list.elements[i]);
                    fputs(");\n", out);
                }
            } else {
                fputs(" = ", out);
                emit_expr(out, s->as.let_stmt.init);
                fputs(";\n", out);
            }
            /* Only auto-print if not a function call and type is whole */
            if (s->as.let_stmt.type && s->as.let_stmt.type->kind == TYPE_WHOLE &&
                !(s->as.let_stmt.init && s->as.let_stmt.init->kind == EXPR_CALL)) {
                emit_indent(out, indent);
                fputs("bsl_print_long_long(bsl_", out); emit_slice(out, s->as.let_stmt.name); fputs(");\n", out);
            } else {
                emit_indent(out, indent);
                fputs("(void)bsl_", out); emit_slice(out, s->as.let_stmt.name); fputs(";\n", out);
            }
            break;
        }
        case STMT_ASSIGN: fputs("bsl_", out); emit_slice(out, s->as.assign_stmt.name); fputs(" = ", out); emit_expr(out, s->as.assign_stmt.value); fputs(";\n", out); break;
        case STMT_RETURN: fputs("return", out); if (s->as.return_expr) { fputc(' ', out); emit_expr(out, s->as.return_expr); } fputs(";\n", out); *emitted_return = true; break;
        case STMT_IF: fputs("if (", out); emit_expr(out, s->as.if_stmt.cond); fputs(") ", out); emit_block(out, &s->as.if_stmt.then_block, indent, false, false, emitted_return); if (s->as.if_stmt.else_block.count > 0) { fputs(" else ", out); emit_block(out, &s->as.if_stmt.else_block, indent, false, false, emitted_return); } else { fputc('\n', out); } break;
        case STMT_WHILE: fputs("while (", out); emit_expr(out, s->as.while_stmt.cond); fputs(") ", out); emit_block(out, &s->as.while_stmt.body, indent, false, false, emitted_return); fputc('\n', out); break;
        case STMT_EXPR: emit_expr(out, s->as.expr); fputs(";\n", out); break;
    }
}

static void emit_block(FILE* out, const Block* b, int indent, bool is_function_body, bool is_main_func, bool* emitted_return) {
    fputs("{\n", out);
    for (size_t i = 0; i < b->count; i++) {
        bool is_last = (i == b->count - 1);
        /* Skip last expression statement in function body (will be implicit return) */
        if (is_function_body && is_last && !(*emitted_return) && b->items[i]->kind == STMT_EXPR && !is_main_func) {
            /* Don't emit as statement; implicit return below will handle it */
        } else {
            emit_stmt(out, b->items[i], indent + 1, is_function_body, emitted_return);
        }
        if (*emitted_return) break;
    }
    /* Implicit return for function body: if last stmt is expr and no explicit return */
    if (is_function_body && !*emitted_return && b->count > 0 && !is_main_func) {
        Stmt* last = b->items[b->count - 1];
        if (last->kind == STMT_EXPR) {
            emit_indent(out, indent + 1);
            fputs("return ", out);
            emit_expr(out, last->as.expr);
            fputs(";\n", out);
            *emitted_return = true;
        }
    }
    emit_indent(out, indent); fputc('}', out);
}

static void emit_func_decl(FILE* out, const Decl* d) {
    if (!d || d->kind != DECL_FUNCTION) return;
    if (is_main(&d->name)) {
        fputs("int main(int argc, char** argv);\n", out);
    } else {
        if (d->as.func_decl.return_type) emit_type(out, d->as.func_decl.return_type);
        else fputs("void", out);
        fputs(" bsl_fn_", out); emit_slice(out, d->name); fputs("(", out);
        if (d->as.func_decl.param_count > 0) {
            for (size_t i = 0; i < d->as.func_decl.param_count; i++) {
                if (i > 0) fputs(", ", out);
                emit_type(out, d->as.func_decl.params[i].type);
            }
        } else {
            fputs("void", out);
        }
        fputs(");\n", out);
    }
}

static void emit_func_def(FILE* out, const Decl* d) {
    if (!d || d->kind != DECL_FUNCTION) return;
    if (is_main(&d->name)) {
        fputs("int main(int argc, char** argv) ", out);
    } else {
        if (d->as.func_decl.return_type) emit_type(out, d->as.func_decl.return_type);
        else fputs("void", out);
        fputs(" bsl_fn_", out); emit_slice(out, d->name); fputs("(", out);
        if (d->as.func_decl.param_count > 0) {
            for (size_t i = 0; i < d->as.func_decl.param_count; i++) {
                if (i > 0) fputs(", ", out);
                emit_type(out, d->as.func_decl.params[i].type);
                fputs(" bsl_", out); emit_slice(out, d->as.func_decl.params[i].name);
            }
        } else {
            fputs("void", out);
        }
        fputs(") ", out);
    }
    bool emitted_return = false;
    emit_block(out, &d->as.func_decl.body, 0, true, is_main(&d->name), &emitted_return);
    fputs("\n\n", out);
}

static void emit_decl(FILE* out, const Decl* d) {
    if (!d) return;
    switch (d->kind) {
        case DECL_STRUCT: fputs("typedef struct ", out); emit_slice(out, d->name); fputs(" {\n", out); if (d->as.struct_decl.field_count > 0) { for (size_t i = 0; i < d->as.struct_decl.field_count; i++) { const Field* f = &d->as.struct_decl.fields[i]; emit_type(out, f->type); fputs(" ", out); emit_slice(out, f->name); fputs(";\n", out); } } fputs("};\n", out); break;
        case DECL_FUNCTION: emit_func_decl(out, d); break;
    }
}

void codegen_program(const Program* prog, FILE* out) {
    if (!prog) return;
    fprintf(out, "#include \"basalt_runtime.h\"\n\n");
    for (size_t i = 0; i < prog->count; i++) emit_decl(out, prog->decls[i]);
    fputs("\n", out);
    for (size_t i = 0; i < prog->count; i++) {
        const Decl* d = prog->decls[i];
        if (d->kind == DECL_FUNCTION) emit_func_def(out, d);
    }
}