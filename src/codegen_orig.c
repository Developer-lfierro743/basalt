        case EXPR_INT:
        case EXPR_FLOAT:
            emit_slice(out, e->as.lit);
            break;
        case EXPR_STRING:
            fputc('"', out);
            for (size_t i = 0; i < e->as.lit.len; i++) {
                char c = e->as.lit.ptr[i];
                if (c == '"' || c == '\\') {
                    fputc('\\', out);
                    fputc(c, out);
                } else if (c == '\n') {
                    fputs("\\n", out);
                } else if (c == '\r') {
                    fputs("\\r", out);
                } else if (c == '\t') {
                    fputs("\\t", out);
                } else {
                    fputc(c, out);
                }
            }
            fputc('"', out);
            break;
        case EXPR_BOOL:
            fputs(e->as.bool_val ? "true" : "false", out);
            break;
        case EXPR_IDENT:
            fputs("bsl_", out);
            emit_slice(out, e->as.lit);
            break;
        case EXPR_FIELD:
            fputc('(', out);
            emit_expr(out, e->as.field.target);
            fputs(").", out);
            emit_slice(out, e->as.field.field);
            break;
        case EXPR_CALL:
            if (e->as.call.callee.len == 5 && memcmp(e->as.call.callee.ptr, "print", 5) == 0) {
                /* print(arg): dispatch based on argument type */
                if (e->as.call.arg_count == 1) {
                    /* Single argument print */
                    Expr* arg = e->as.call.args[0];
                    fputs("bsl_print(", out);
                    switch (arg->kind) {
                        case EXPR_INT:
                        case EXPR_FLOAT:
                            /* Whole/fraction numbers: use print_long_long */
                            fputs("bsl_print_long_long(", out);
                            emit_expr(out, arg);
                            fputs(")", out);
                            break;
                        case EXPR_STRING:
                            /* String literals/vars: use bsl_print */
                            emit_expr(out, arg);
                            break;
                        case EXPR_BOOL:
                            /* Booleans: print true/false as strings */
                            if (arg->as.bool_val) {
                                fputs("true", out);
                            } else {
                                fputs("false", out);
                            }
                            break;
                        case EXPR_IDENT:
                            /* Variable reference: use bsl_print (assumes text type) */
                            fputs("bsl_", out);
                            emit_slice(out, arg->as.lit);
                            break;
                        default:
                            /* Other expressions: just emit the expr */
                            emit_expr(out, arg);
                            break;
                    }
                    fputs(")", out);
                    break;
                }
                /* Multiple arguments */
                fputs("bsl_print(", out);
                for (size_t i = 0; i < e->as.call.arg_count; i++) {
                    if (i > 0) fputs(", ", out);
                    Expr* arg = e->as.call.args[i];
                    switch (arg->kind) {
                        case EXPR_INT:
                        case EXPR_FLOAT:
                            fputs("bsl_print_long_long(", out);
                            emit_expr(out, arg);
                            fputs(")", out);
                            break;
                        case EXPR_STRING:
                            emit_expr(out, arg);
                            break;
                        default:
                            emit_expr(out, arg);
                            break;
                    }
                }
                fputs(")", out);
                break;
        case EXPR_BINARY:
            fputc('(', out);
