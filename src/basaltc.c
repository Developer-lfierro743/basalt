/* basaltc.c - Stage-0 Basalt bootstrap compiler (written in C).
 *
 * This is the FIRST compiler. It cannot be written in Basalt yet:
 * Basalt does not exist until this program compiles .basalt programs.
 * Stage 1 (see docs/ROADMAP.md) rewrites this compiler in Basalt
 * itself, using stage 0 to build it. That is the bootstrap path.
 *
 * Pipeline: lexer -> parser -> checker (strict) -> C11 codegen.
 * Output is readable C11 that cc/clang/gcc turn into a native binary.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>
#include <stdarg.h>
#include <math.h>

/* ---------- small utilities ---------- */
static void *xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) { fprintf(stderr, "basaltc: out of memory\n"); exit(2); }
    return p;
}
static void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) { fprintf(stderr, "basaltc: out of memory\n"); exit(2); }
    return q;
}
static char *xstrdup(const char *s) {
    size_t n = strlen(s) + 1; char *p = xmalloc(n); memcpy(p, s, n); return p;
}
static char *xstrndup(const char *s, size_t n) {
    char *p = xmalloc(n + 1); memcpy(p, s, n); p[n] = 0; return p;
}
static char *xasprintf(const char *fmt, ...) {
    char buf[4096]; va_list ap; va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    return xstrdup(buf);
}

/* growable string buffer, used by codegen to build expressions */
typedef struct { char *buf; size_t len, cap; } StrBuf;
static void sb_init(StrBuf *s) { s->cap = 64; s->len = 0; s->buf = xmalloc(64); s->buf[0] = 0; }
static void sb_addn(StrBuf *s, const char *t, size_t n) {
    if (s->len + n + 1 > s->cap) { while (s->len + n + 1 > s->cap) s->cap *= 2; s->buf = xrealloc(s->buf, s->cap); }
    memcpy(s->buf + s->len, t, n); s->len += n; s->buf[s->len] = 0;
}
static void sb_add(StrBuf *s, const char *t) { sb_addn(s, t, strlen(t)); }
static void sb_addf(StrBuf *s, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    va_list ap2; va_copy(ap2, ap);
    int need = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (need < 0) { va_end(ap2); return; }
    char *tmp = xmalloc((size_t)need + 1);
    vsnprintf(tmp, (size_t)need + 1, fmt, ap2);
    va_end(ap2);
    sb_add(s, tmp);
    free(tmp);
}

/* ---------- diagnostics ---------- */
static int g_errors = 0;
static int g_first_err_line = 0;
static void diag(const char *file, int line, int col, const char *fmt, ...) {
    char msg[1024]; va_list ap; va_start(ap, fmt); vsnprintf(msg, sizeof msg, fmt, ap); va_end(ap);
    fprintf(stderr, "%s:%d:%d: error: %s\n", file, line, col, msg);
    if (g_errors == 0) g_first_err_line = line;
    g_errors++;
}

/* ---------- types ---------- */
enum { T_ERROR=0, T_WHOLE, T_SMALL, T_BYTE, T_FRACTION, T_TRUTH, T_TEXT, T_NOTHING, T_LIST, T_STRUCT };
typedef struct Type Type;
struct Type { int kind; Type *elemp; const char *sname; }; /* elemp: element type for T_LIST; sname: struct name for T_STRUCT */
static Type mk_type(int kind) { Type t; t.kind = kind; t.elemp = NULL; t.sname = NULL; return t; }
static Type mk_list(Type elem) { Type t; t.kind = T_LIST; Type *p = xmalloc(sizeof *p); *p = elem; t.elemp = p; t.sname = NULL; return t; }
static Type mk_struct(const char *name) { Type t; t.kind = T_STRUCT; t.elemp = NULL; t.sname = name; return t; }
static int type_equal(Type a, Type b) {
    if (a.kind != b.kind) return 0;
    if (a.kind == T_LIST) return type_equal(*a.elemp, *b.elemp);
    if (a.kind == T_STRUCT) return !strcmp(a.sname, b.sname);
    return 1;
}
/* list nesting depth (0 for non-lists) and innermost base kind */
static int type_list_depth(Type t) { int d = 0; while (t.kind == T_LIST) { d++; t = *t.elemp; } return d; }
static int type_innermost(Type t) { while (t.kind == T_LIST) t = *t.elemp; return t.kind; }
/* stage-2.0 validity: base scalar/text innermost, nesting depth <= 2 */
static int type_valid_deep(Type t) {
    int k = type_innermost(t);
    if (type_list_depth(t) > 2) return 0;
    return k == T_WHOLE || k == T_SMALL || k == T_BYTE || k == T_FRACTION || k == T_TRUTH || k == T_TEXT || k == T_STRUCT;
}
static const char *type_name(Type t) {
    switch (t.kind) {
        case T_WHOLE: return "whole"; case T_SMALL: return "small"; case T_BYTE: return "byte";
        case T_FRACTION: return "fraction"; case T_TRUTH: return "truth"; case T_TEXT: return "text";
        case T_NOTHING: return "nothing"; case T_LIST: return "list";
        case T_STRUCT: return t.sname;
        default: return "<error>";
    }
}
static int type_is_int(int k) { return k == T_WHOLE || k == T_SMALL || k == T_BYTE; }
static int type_is_num(int k) { return type_is_int(k) || k == T_FRACTION; }

/* ---------- lexer ---------- */
enum {
    TK_EOF=0, TK_IDENT, TK_WHOLE_LIT, TK_FRACTION_LIT, TK_TEXT_LIT,
    TK_MAKE, TK_FUNCTION, TK_MAIN, TK_CONSTANT, TK_EXTERN, TK_LET, TK_IF, TK_ELSE, TK_WHILE,
    TK_RETURN, TK_PRINT, TK_BREAK, TK_CONTINUE, TK_IMPORT,
    TK_AND, TK_OR, TK_NOT, TK_AS, TK_TRUE, TK_FALSE, TK_LIST, TK_OF,
    TK_LPAREN, TK_RPAREN, TK_LBRACE, TK_RBRACE, TK_LBRACKET, TK_RBRACKET, TK_COMMA, TK_COLON, TK_SEMI,
    TK_ASSIGN, TK_EQ, TK_NE, TK_LT, TK_LE, TK_GT, TK_GE,
    TK_PLUS, TK_MINUS, TK_STAR, TK_SLASH, TK_PERCENT, TK_ARROW,
    TK_STRUCT, TK_DOT
};
typedef struct {
    int kind; char *text;          /* ident text / decoded string literal */
    int64_t ival; double fval;
    int line, col; const char *file;
} Token;
typedef struct { Token *toks; int n, cap; } TokenList;

static void tl_push(TokenList *tl, Token t) {
    if (tl->n == tl->cap) { tl->cap = tl->cap ? tl->cap * 2 : 256; tl->toks = xrealloc(tl->toks, tl->cap * sizeof(Token)); }
    tl->toks[tl->n++] = t;
}

static const struct { const char *word; int kind; } KEYWORDS[] = {
    {"make",TK_MAKE},{"function",TK_FUNCTION},{"extern",TK_EXTERN},{"main",TK_MAIN},{"constant",TK_CONSTANT},
    {"let",TK_LET},{"if",TK_IF},{"else",TK_ELSE},{"while",TK_WHILE},{"return",TK_RETURN},
    {"print",TK_PRINT},{"break",TK_BREAK},{"continue",TK_CONTINUE},{"import",TK_IMPORT},
    {"and",TK_AND},{"or",TK_OR},{"not",TK_NOT},{"as",TK_AS},{"true",TK_TRUE},
    {"false",TK_FALSE},{"list",TK_LIST},{"of",TK_OF},{"struct",TK_STRUCT},{NULL,0}
};

static char *read_whole_file(const char *path, const char *from_file, int line, int col) {
    FILE *f = fopen(path, "rb");
    if (!f) { diag(from_file, line, col, "cannot open file '%s'", path); return NULL; }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz < 0) sz = 0;
    char *buf = xmalloc((size_t)sz + 1);
    size_t rd = fread(buf, 1, (size_t)sz, f); buf[rd] = 0; fclose(f);
    return buf;
}

static TokenList lex_file(const char *path, const char *from_file, int fl, int fc) {
    TokenList tl; memset(&tl, 0, sizeof tl);
    char *src = read_whole_file(path, from_file, fl, fc);
    if (!src) { Token t; memset(&t,0,sizeof t); t.kind = TK_EOF; t.file = path; t.text = xstrdup(""); tl_push(&tl,t); return tl; }
    int pos = 0, line = 1, col = 1;
    #define ADV() do { if (src[pos]=='\n'){line++;col=1;} else col++; pos++; } while(0)
    while (src[pos]) {
        char c = src[pos];
        if (c==' '||c=='\t'||c=='\r'||c=='\n') { ADV(); continue; }
        if (c=='/' && src[pos+1]=='/') { while (src[pos] && src[pos]!='\n') ADV(); continue; }
        if (c=='/' && src[pos+1]=='*') { ADV(); ADV(); while (src[pos] && !(src[pos]=='*' && src[pos+1]=='/')) ADV(); ADV(); continue; }
        if (c=='(' && src[pos+1]=='*') { ADV(); ADV(); while (src[pos] && !(src[pos]=='*' && src[pos+1]==')')) ADV(); ADV(); continue; }
        Token t; memset(&t, 0, sizeof t); t.file = path; t.line = line; t.col = col;
        if (isalpha((unsigned char)c) || c=='_') {
            int start = pos;
            while (isalnum((unsigned char)src[pos]) || src[pos]=='_') ADV();
            t.text = xstrndup(src+start, (size_t)(pos-start));
            t.kind = TK_IDENT;
            for (int i = 0; KEYWORDS[i].word; i++)
                if (!strcmp(t.text, KEYWORDS[i].word)) { t.kind = KEYWORDS[i].kind; break; }
            tl_push(&tl, t); continue;
        }
        if (isdigit((unsigned char)c)) {
            int start = pos, is_frac = 0;
            while (isdigit((unsigned char)src[pos])) ADV();
            if (src[pos]=='.' && isdigit((unsigned char)src[pos+1])) {
                is_frac = 1; ADV();
                while (isdigit((unsigned char)src[pos])) ADV();
            }
            t.text = xstrndup(src+start, (size_t)(pos-start));
            if (is_frac) { t.kind = TK_FRACTION_LIT; t.fval = strtod(t.text, NULL); }
            else { t.kind = TK_WHOLE_LIT; t.ival = strtoll(t.text, NULL, 10); }
            tl_push(&tl, t); continue;
        }
        if (c=='"') {
            ADV(); StrBuf sb; sb_init(&sb);
            int closed = 0;
            while (src[pos]) {
                if (src[pos]=='"') { ADV(); closed = 1; break; }
                if (src[pos]=='\n') break;
                if (src[pos]=='\\' && src[pos+1]) {
                    ADV(); char e = src[pos]; ADV();
                    char out = (e=='n')?'\n':(e=='t')?'\t':(e=='r')?'\r':(e=='\\')?'\\':(e=='"')?'"':e;
                    sb_addn(&sb, &out, 1); continue;
                }
                sb_addn(&sb, src+pos, 1); ADV();
            }
            if (!closed) diag(path, t.line, t.col, "unterminated text literal");
            t.kind = TK_TEXT_LIT; t.text = sb.buf;
            tl_push(&tl, t); continue;
        }
        ADV();
        t.text = xstrndup(src+pos-1,1);
        switch (c) {
            case '(': t.kind = TK_LPAREN; break;
            case ')': t.kind = TK_RPAREN; break;
            case '{': t.kind = TK_LBRACE; break;
            case '}': t.kind = TK_RBRACE; break;
            case '[': t.kind = TK_LBRACKET; break;
            case ']': t.kind = TK_RBRACKET; break;
            case ',': t.kind = TK_COMMA; break;
            case ':': t.kind = TK_COLON; break;
            case ';': t.kind = TK_SEMI; break;
            case '+': t.kind = TK_PLUS; break;
            case '*': t.kind = TK_STAR; break;
            case '/': t.kind = TK_SLASH; break;
            case '%': t.kind = TK_PERCENT; break;
            case '.': t.kind = TK_DOT; break;
            case '=':
                if (src[pos]=='=') { ADV(); t.kind = TK_EQ; t.text = xstrdup("=="); } else t.kind = TK_ASSIGN;
                break;
            case '!':
                if (src[pos]=='=') { ADV(); t.kind = TK_NE; t.text = xstrdup("!="); }
                else { t.kind = TK_NOT; t.text = xstrdup("not"); }
                break;
            case '<':
                if (src[pos]=='=') { ADV(); t.kind = TK_LE; t.text = xstrdup("<="); } else t.kind = TK_LT;
                break;
            case '>':
                if (src[pos]=='=') { ADV(); t.kind = TK_GE; t.text = xstrdup(">="); } else t.kind = TK_GT;
                break;
            case '-':
                if (src[pos]=='>') { ADV(); t.kind = TK_ARROW; t.text = xstrdup("->"); } else t.kind = TK_MINUS;
                break;
            default:
                diag(path, t.line, t.col, "unexpected character '%c'", c); continue;
        }
        tl_push(&tl, t);
    }
    Token eof; memset(&eof,0,sizeof eof); eof.kind = TK_EOF; eof.file = path; eof.line = line; eof.col = col; eof.text = xstrdup("");
    tl_push(&tl, eof);
    #undef ADV
    return tl;
}

/* ---------- AST ---------- */
enum { E_WHOLE_LIT, E_FRACTION_LIT, E_TEXT_LIT, E_TRUTH_LIT, E_VAR, E_CALL, E_BINOP, E_UNOP, E_CAST, E_LIST_LIT, E_INDEX, E_STRUCT_LIT, E_FIELD };
enum { OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD, OP_EQ, OP_NE, OP_LT, OP_LE, OP_GT, OP_GE, OP_AND, OP_OR, OP_NOT, OP_NEG };
typedef struct Expr {
    int kind; int op; Token tok;
    int64_t ival; double fval; int bval; char *text; /* var name / call name / text literal */
    const char *ns; /* namespace qualifier: "m" for `m.f(...)` / `m.Point { ... }` (text is "m.f"), else NULL */
    Type cast_type; Type resolved;
    char **fields; int nfields;      /* E_STRUCT_LIT field names (parallel to args) */
    struct Expr *left, *right;
    struct Expr **args; int nargs;
} Expr;
enum { S_LET, S_ASSIGN, S_INDEX_ASSIGN, S_FIELD_ASSIGN, S_IF, S_WHILE, S_RETURN, S_PRINT, S_BREAK, S_CONTINUE, S_EXPR };
typedef struct Stmt {
    int kind; Token tok;
    char *name; Type type;           /* let / assign / field-assign root */
    char **path; int npath;          /* S_FIELD_ASSIGN: field chain after root */
    Expr *expr;
    Expr *expr2;                     /* index-assign: index expr (value is in expr2) */
    struct Stmt *body;               /* block, or if/while body */
    struct Stmt *else_body;
    int else_is_if;                    /* 1 when else_body came from `else if` */
    struct Stmt *next;
} Stmt;
typedef struct { char *name; Type type; Token tok; } Param;
typedef struct Func {
    char *name; int is_main; int is_extern; Token tok;
    Param *params; int nparams;
    Type ret;
    Stmt *body;
    const char *ns; /* namespace tag for namespaced-import functions, else NULL */
    struct Func *next;
} Func;
typedef struct Const { char *name; Type type; Expr *value; Token tok; const char *ns; struct Const *next; } Const;

static Func *g_funcs = NULL, *g_funcs_tail = NULL;
typedef struct StructDecl {
    char *name; char **fnames; Type *ftypes; int nfields; Token tok;
    int state; /* checker DFS: 0 unvisited, 1 visiting, 2 done */
    const char *ns; /* namespace tag; name is then the canonical "ns.Name" */
    struct StructDecl *next;
} StructDecl;
/* stage-2.2 namespaced imports (`import "f.basalt" as Name`): the imported
 * file's functions/structs/constants live in these lists tagged with the
 * namespace, NOT merged into the g_* globals, so they are reachable only
 * as Name.member from the importing program. */
static Func *g_ns_funcs = NULL, *g_ns_funcs_tail = NULL;
static StructDecl *g_structs = NULL, *g_structs_tail = NULL;
static StructDecl *g_ns_structs = NULL, *g_ns_structs_tail = NULL;
static Const *g_consts = NULL, *g_consts_tail = NULL;
static Const *g_ns_consts = NULL, *g_ns_consts_tail = NULL;
static const char *g_cur_ns = NULL; /* namespace tag while parsing an aliased import subtree */
typedef struct AliasDecl { char *alias; Token tok; struct AliasDecl *next; } AliasDecl;
static AliasDecl *g_aliases = NULL, *g_aliases_tail = NULL;
static AliasDecl *find_alias(const char *name) {
    for (AliasDecl *a = g_aliases; a; a = a->next) if (!strcmp(a->alias, name)) return a;
    return NULL;
}
static StructDecl *find_struct(const char *name) {
    for (StructDecl *s = g_structs; s; s = s->next) if (!strcmp(s->name, name)) return s;
    for (StructDecl *s = g_ns_structs; s; s = s->next) if (!strcmp(s->name, name)) return s;
    return NULL;
}
/* ns-scoped lookups take the BARE member name; ns structs store the
 * canonical "ns.Name" as their key, so strip the prefix when matching. */
static const char *ns_bare_name(const char *qname) {
    const char *dot = strrchr(qname, '.');
    return dot ? dot + 1 : qname;
}
static Func *find_ns_func(const char *ns, const char *name) {
    for (Func *f = g_ns_funcs; f; f = f->next)
        if (f->ns && !strcmp(f->ns, ns) && !f->is_main && !strcmp(f->name, name)) return f;
    return NULL;
}
static StructDecl *find_ns_struct(const char *ns, const char *name) {
    for (StructDecl *s = g_ns_structs; s; s = s->next) {
        if (!s->ns || strcmp(s->ns, ns)) continue;
        if (!strcmp(ns_bare_name(s->name), name)) return s;
    }
    return NULL;
}
static Const *find_ns_const(const char *ns, const char *name) {
    for (Const *c = g_ns_consts; c; c = c->next)
        if (c->ns && !strcmp(c->ns, ns) && !strcmp(c->name, name)) return c;
    return NULL;
}
static Func *find_global_func(const char *name) {
    for (Func *f = g_funcs; f; f = f->next) if (!f->is_main && !strcmp(f->name, name)) return f;
    return NULL;
}
/* C identifier for a struct name: namespaced structs are canonical
 * "ns.Name", so the dot becomes an underscore (BasaltStruct_ns_Name). */
static char *c_struct_tag(const char *sname) {
    char *s = xstrdup(sname);
    for (char *q = s; *q; q++) if (*q == '.') *q = '_';
    return s;
}

static Expr *new_expr(int kind, Token tok) { Expr *e = xmalloc(sizeof *e); memset(e,0,sizeof *e); e->kind = kind; e->tok = tok; e->resolved = mk_type(T_ERROR); return e; }
static Stmt *new_stmt(int kind, Token tok) { Stmt *s = xmalloc(sizeof *s); memset(s,0,sizeof *s); s->kind = kind; s->tok = tok; s->type = mk_type(T_ERROR); return s; }
static void stmt_list_push(Stmt **head, Stmt **tail, Stmt *s) {
    if (!*head) *head = s; else (*tail)->next = s; *tail = s;
}

/* ---------- parser ---------- */
typedef struct { TokenList tl; int pos; char *path; } Parser;
static Token *p_peek(Parser *p) { return &p->tl.toks[p->pos]; }
static Token *p_next(Parser *p) { Token *t = &p->tl.toks[p->pos]; if (p->pos < p->tl.n - 1) p->pos++; return t; }
static int p_accept(Parser *p, int kind) { if (p_peek(p)->kind == kind) { p_next(p); return 1; } return 0; }
static int p_expect(Parser *p, int kind, const char *what) {
    if (p_peek(p)->kind == kind) { p_next(p); return 1; }
    Token *t = p_peek(p);
    diag(t->file, t->line, t->col, "expected %s but found '%s'", what, t->text[0] ? t->text : "<eof>");
    return 0;
}
static void p_err(Parser *p, Token *t, const char *fmt, ...) {
    char msg[512]; va_list ap; va_start(ap, fmt); vsnprintf(msg, sizeof msg, fmt, ap); va_end(ap);
    diag(t->file, t->line, t->col, "%s", msg); (void)p;
}

static Type parse_type(Parser *p) {
    Token *t = p_peek(p);
    if (t->kind == TK_LIST) {
        p_next(p); p_expect(p, TK_OF, "'of' after 'list'");
        Type el = parse_type(p);
        return mk_list(el);
    }
    if (t->kind != TK_IDENT) { p_err(p, t, "expected a type name"); p_next(p); return mk_type(T_ERROR); }
    p_next(p);
    if (!strcmp(t->text,"whole")) return mk_type(T_WHOLE);
    if (!strcmp(t->text,"small")) return mk_type(T_SMALL);
    if (!strcmp(t->text,"byte")) return mk_type(T_BYTE);
    if (!strcmp(t->text,"fraction")) return mk_type(T_FRACTION);
    if (!strcmp(t->text,"truth")) return mk_type(T_TRUTH);
    if (!strcmp(t->text,"text")) return mk_type(T_TEXT);
    if (!strcmp(t->text,"nothing")) return mk_type(T_NOTHING);
    if (find_struct(t->text)) return mk_struct(t->text);
    /* inside a namespaced import, the file's own structs are used bare
     * (declare-before-use makes this parse-time lookup sound) */
    if (g_cur_ns) {
        StructDecl *nsd = find_ns_struct(g_cur_ns, t->text);
        if (nsd) return mk_struct(nsd->name);
    }
    /* qualified type position `Name.StructName` against a namespaced import */
    if (p_peek(p)->kind == TK_DOT && p->pos + 1 < p->tl.n && p->tl.toks[p->pos+1].kind == TK_IDENT) {
        p_next(p); /* '.' */
        Token *nn = p_next(p);
        char *qname = xasprintf("%s.%s", t->text, nn->text);
        if (find_struct(qname)) return mk_struct(qname);
        if (find_alias(t->text))
            p_err(p, t, "namespace '%s' has no struct '%s'", t->text, nn->text);
        else
            p_err(p, t, "unknown type '%s' (no namespace '%s' is imported with 'as')", qname, t->text);
        return mk_type(T_ERROR);
    }
    p_err(p, t, "unknown type '%s' (whole, small, byte, fraction, truth, text, nothing, or a declared struct name)", t->text);
    return mk_type(T_ERROR);
}

static Expr *parse_expr(Parser *p);
static Stmt *parse_block(Parser *p);
static void parse_program_file(const char *path, const char *from_file, int fl, int fc, const char *alias);

static Expr *parse_primary(Parser *p) {
    Token *t = p_peek(p);
    Expr *e = NULL;
    switch (t->kind) {
        case TK_WHOLE_LIT: p_next(p); e = new_expr(E_WHOLE_LIT, *t); e->ival = t->ival; break;
        case TK_FRACTION_LIT: p_next(p); e = new_expr(E_FRACTION_LIT, *t); e->fval = t->fval; break;
        case TK_TEXT_LIT: p_next(p); e = new_expr(E_TEXT_LIT, *t); e->text = t->text; break;
        case TK_TRUE: p_next(p); e = new_expr(E_TRUTH_LIT, *t); e->bval = 1; break;
        case TK_FALSE: p_next(p); e = new_expr(E_TRUTH_LIT, *t); e->bval = 0; break;
        case TK_LPAREN: {
            p_next(p); e = parse_expr(p); p_expect(p, TK_RPAREN, "')'");
            break;
        }
        case TK_LBRACKET: {
            p_next(p); e = new_expr(E_LIST_LIT, *t);
            int cap = 0;
            if (p_peek(p)->kind != TK_RBRACKET) {
                for (;;) {
                    if (e->nargs == cap) { cap = cap ? cap*2 : 4; e->args = xrealloc(e->args, cap*sizeof(Expr*)); }
                    e->args[e->nargs++] = parse_expr(p);
                    if (!p_accept(p, TK_COMMA)) break;
                }
            }
            p_expect(p, TK_RBRACKET, "']' after list elements");
            break;
        }
        case TK_IDENT: {
            p_next(p);
            /* stage-2.2: `Alias.member` in expression position (call, struct
             * literal, or value). e->text keeps the qualified source text so
             * the --ast dump shows `m.f(...)` / `m.Point { ... }`. */
            const char *ename = t->text;
            const char *nsname = NULL;
            AliasDecl *al = find_alias(t->text);
            if (al && p_peek(p)->kind == TK_DOT && p->pos + 1 < p->tl.n && p->tl.toks[p->pos+1].kind == TK_IDENT) {
                p_next(p); /* '.' */
                Token *nn = p_next(p);
                nsname = al->alias;
                ename = xasprintf("%s.%s", al->alias, nn->text);
            }
            if (p_peek(p)->kind == TK_LPAREN) {
                p_next(p); e = new_expr(E_CALL, *t); e->text = (char*)ename; e->ns = nsname;
                int cap = 0;
                if (p_peek(p)->kind != TK_RPAREN) {
                    for (;;) {
                        if (e->nargs == cap) { cap = cap ? cap*2 : 4; e->args = xrealloc(e->args, cap*sizeof(Expr*)); }
                        e->args[e->nargs++] = parse_expr(p);
                        if (!p_accept(p, TK_COMMA)) break;
                    }
                }
                p_expect(p, TK_RPAREN, "')' after call arguments");
            } else if (p_peek(p)->kind == TK_LBRACE) {
                StructDecl *lit = find_struct(ename);
                if (!lit && !nsname && g_cur_ns) {
                    /* bare struct literal inside a namespaced import */
                    StructDecl *nsd = find_ns_struct(g_cur_ns, t->text);
                    if (nsd) { lit = nsd; ename = nsd->name; }
                }
                if (lit) {
                    p_next(p); /* '{' */
                    e = new_expr(E_STRUCT_LIT, *t); e->text = (char*)ename; e->ns = nsname;
                    int cap = 0;
                    if (p_peek(p)->kind != TK_RBRACE) {
                        for (;;) {
                            Token *fnm = p_peek(p);
                            if (fnm->kind == TK_IDENT) p_next(p);
                            else p_err(p, fnm, "expected a field name in struct literal");
                            p_expect(p, TK_COLON, "':' after the struct field name");
                            if (e->nargs == cap) { cap = cap ? cap*2 : 4; e->args = xrealloc(e->args, cap*sizeof(Expr*)); e->fields = xrealloc(e->fields, cap*sizeof(char*)); }
                            e->fields[e->nargs] = fnm->text;
                            e->args[e->nargs++] = parse_expr(p);
                            e->nfields = e->nargs;
                            if (!p_accept(p, TK_COMMA)) break;
                        }
                    }
                    p_expect(p, TK_RBRACE, "'}' after struct literal fields");
                } else { e = new_expr(E_VAR, *t); e->text = (char*)ename; e->ns = nsname; }
            } else { e = new_expr(E_VAR, *t); e->text = (char*)ename; e->ns = nsname; }
            break;
        }
        default:
            p_err(p, t, "expected an expression but found '%s'", t->text[0]?t->text:"<eof>");
            p_next(p); e = new_expr(E_WHOLE_LIT, *t); e->ival = 0; break;
    }
    /* postfix: indexing xs[i] and casts expr as TYPE */
    for (;;) {
        if (p_peek(p)->kind == TK_LBRACKET) {
            Token *bt = p_next(p);
            Expr *idx = new_expr(E_INDEX, *bt);
            idx->left = e;
            idx->right = parse_expr(p);
            p_expect(p, TK_RBRACKET, "']' after the index");
            e = idx;
            continue;
        }
        if (p_peek(p)->kind == TK_DOT) {
            Token *dt = p_next(p);
            Expr *fld = new_expr(E_FIELD, *dt);
            fld->left = e;
            Token *fnm = p_peek(p);
            if (fnm->kind == TK_IDENT) { p_next(p); fld->text = fnm->text; }
            else { p_err(p, fnm, "expected a field name after '.'"); fld->text = xstrdup("_"); }
            e = fld;
            continue;
        }
        if (p_peek(p)->kind == TK_AS) {
            Token *at = p_next(p);
            Expr *cast = new_expr(E_CAST, *at);
            cast->left = e;
            cast->cast_type = parse_type(p);
            e = cast;
            continue;
        }
        break;
    }
    return e;
}
static Expr *parse_unary(Parser *p) {
    Token *t = p_peek(p);
    if (t->kind == TK_NOT || t->kind == TK_MINUS) {
        p_next(p);
        Expr *e = new_expr(E_UNOP, *t); e->op = (t->kind == TK_NOT) ? OP_NOT : OP_NEG;
        e->left = parse_unary(p); return e;
    }
    return parse_primary(p);
}
static Expr *parse_bin_level(Parser *p, Expr *(*sub)(Parser*), const int *kinds, const int *ops, int n) {
    Expr *left = sub(p);
    for (;;) {
        int found = -1;
        for (int i = 0; i < n; i++) if (p_peek(p)->kind == kinds[i]) found = i;
        if (found < 0) break;
        Token *t = p_next(p);
        Expr *e = new_expr(E_BINOP, *t); e->op = ops[found]; e->left = left; e->right = sub(p);
        left = e;
    }
    return left;
}
static Expr *parse_mul(Parser *p) { static const int k[]={TK_STAR,TK_SLASH,TK_PERCENT}; static const int o[]={OP_MUL,OP_DIV,OP_MOD}; return parse_bin_level(p, parse_unary, k, o, 3); }
static Expr *parse_add(Parser *p) { static const int k[]={TK_PLUS,TK_MINUS}; static const int o[]={OP_ADD,OP_SUB}; return parse_bin_level(p, parse_mul, k, o, 2); }
static Expr *parse_cmp(Parser *p) { static const int k[]={TK_EQ,TK_NE,TK_LT,TK_LE,TK_GT,TK_GE}; static const int o[]={OP_EQ,OP_NE,OP_LT,OP_LE,OP_GT,OP_GE}; return parse_bin_level(p, parse_add, k, o, 6); }
static Expr *parse_and(Parser *p) { static const int k[]={TK_AND}; static const int o[]={OP_AND}; return parse_bin_level(p, parse_cmp, k, o, 1); }
static Expr *parse_expr(Parser *p) { static const int k[]={TK_OR}; static const int o[]={OP_OR}; return parse_bin_level(p, parse_and, k, o, 1); }

static Stmt *parse_stmt(Parser *p) {
    Token *t = p_peek(p);
    Stmt *s = NULL;
    switch (t->kind) {
        case TK_LET: {
            p_next(p); s = new_stmt(S_LET, *t);
            Token *name = p_peek(p);
            if (name->kind == TK_IDENT) { p_next(p); s->name = name->text; }
            else { p_err(p, name, "expected a variable name after 'let'"); s->name = xstrdup("_"); }
            p_expect(p, TK_COLON, "':' and a type after the variable name");
            s->type = parse_type(p);
            if (p_accept(p, TK_ASSIGN)) s->expr = parse_expr(p);
            break;
        }
        case TK_IF: {
            p_next(p); s = new_stmt(S_IF, *t);
            s->expr = parse_expr(p);
            s->body = parse_block(p);
            if (p_peek(p)->kind == TK_ELSE) {
                p_next(p);
                if (p_peek(p)->kind == TK_IF) {
                    Stmt *inner = parse_stmt(p);
                    s->else_body = inner; /* single-stmt chain */
                    s->else_is_if = 1;
                } else s->else_body = parse_block(p);
            }
            break;
        }
        case TK_WHILE: {
            p_next(p); s = new_stmt(S_WHILE, *t);
            s->expr = parse_expr(p);
            s->body = parse_block(p);
            break;
        }
        case TK_RETURN: {
            p_next(p); s = new_stmt(S_RETURN, *t);
            int k = p_peek(p)->kind;
            if (k != TK_RBRACE && k != TK_EOF) s->expr = parse_expr(p);
            break;
        }
        case TK_PRINT: {
            p_next(p); s = new_stmt(S_PRINT, *t);
            s->expr = parse_expr(p);
            break;
        }
        case TK_BREAK: p_next(p); s = new_stmt(S_BREAK, *t); break;
        case TK_CONTINUE: p_next(p); s = new_stmt(S_CONTINUE, *t); break;
        case TK_IDENT: {
            if (p->pos + 1 < p->tl.n && p->tl.toks[p->pos+1].kind == TK_ASSIGN) {
                p_next(p); s = new_stmt(S_ASSIGN, *t); s->name = t->text;
                p_next(p); /* '=' */
                s->expr = parse_expr(p);
            } else if (p->pos + 1 < p->tl.n && p->tl.toks[p->pos+1].kind == TK_LBRACKET) {
                /* tentative index-assignment: name[index] = value */
                int save = p->pos;
                p_next(p); p_next(p); /* name, '[' */
                Expr *idx = parse_expr(p);
                p_expect(p, TK_RBRACKET, "']' after the index");
                if (p_peek(p)->kind == TK_ASSIGN) {
                    p_next(p); /* '=' */
                    s = new_stmt(S_INDEX_ASSIGN, *t); s->name = t->text;
                    s->expr = idx;
                    s->expr2 = parse_expr(p);
                } else {
                    p->pos = save; /* not an assignment: reparse as expression */
                    s = new_stmt(S_EXPR, *t);
                    s->expr = parse_expr(p);
                }
            } else if (p->pos + 1 < p->tl.n && p->tl.toks[p->pos+1].kind == TK_DOT) {
                /* tentative field-assignment: name.field.field = value */
                int save = p->pos;
                p_next(p); /* name */
                char **path = NULL; int npath = 0, pcap = 0;
                while (p_peek(p)->kind == TK_DOT) {
                    p_next(p); /* '.' */
                    Token *fnm = p_peek(p);
                    if (fnm->kind == TK_IDENT) p_next(p);
                    else { p_err(p, fnm, "expected a field name after '.'"); fnm = fnm; }
                    if (npath == pcap) { pcap = pcap ? pcap*2 : 4; path = xrealloc(path, pcap*sizeof(char*)); }
                    path[npath++] = fnm->text;
                }
                if (p_peek(p)->kind == TK_ASSIGN) {
                    p_next(p); /* '=' */
                    s = new_stmt(S_FIELD_ASSIGN, *t); s->name = t->text;
                    s->path = path; s->npath = npath;
                    s->expr = parse_expr(p);
                } else {
                    p->pos = save; /* not an assignment: reparse as expression */
                    s = new_stmt(S_EXPR, *t);
                    s->expr = parse_expr(p);
                }
            } else {
                s = new_stmt(S_EXPR, *t);
                s->expr = parse_expr(p);
            }
            break;
        }
        default:
            p_err(p, t, "expected a statement but found '%s'", t->text[0]?t->text:"<eof>");
            p_next(p); s = new_stmt(S_EXPR, *t); s->expr = new_expr(E_WHOLE_LIT, *t);
            break;
    }
    p_accept(p, TK_SEMI); /* optional semicolons are tolerated, not required */
    return s;
}
static Stmt *parse_block(Parser *p) {
    Stmt *head = NULL, *tail = NULL;
    if (!p_expect(p, TK_LBRACE, "'{' to start a block")) return head;
    while (p_peek(p)->kind != TK_RBRACE && p_peek(p)->kind != TK_EOF) {
        Stmt *s = parse_stmt(p);
        if (s) stmt_list_push(&head, &tail, s);
    }
    p_expect(p, TK_RBRACE, "'}' to close a block");
    return head;
}

static char *join_path(const char *file, const char *rel) {
    const char *slash = strrchr(file, '/');
    if (!slash) return xstrdup(rel);
    size_t dlen = (size_t)(slash - file) + 1;
    char *out = xmalloc(dlen + strlen(rel) + 1);
    memcpy(out, file, dlen); strcpy(out + dlen, rel);
    return out;
}
/* import stack for cycle detection: paths as written/joined */
static char **g_import_stack = NULL; static int g_isp_n = 0, g_isp_cap = 0;
static int import_on_stack(const char *path) {
    for (int i = 0; i < g_isp_n; i++) if (!strcmp(g_import_stack[i], path)) return 1;
    return 0;
}

static void parse_program_file(const char *path, const char *from_file, int fl, int fc, const char *alias) {
    int just_extern = 0;  /* track make extern */
    if (import_on_stack(path)) {
        diag(from_file, fl, fc, "import cycle involving '%s'", path); return;
    }
    if (g_isp_n == g_isp_cap) { g_isp_cap = g_isp_cap ? g_isp_cap*2 : 16; g_import_stack = xrealloc(g_import_stack, g_isp_cap*sizeof(char*)); }
    g_import_stack[g_isp_n++] = xstrdup(path);
    Parser p; memset(&p, 0, sizeof p); p.path = (char*)path;
    p.tl = lex_file(path, from_file, fl, fc);
    const char *saved_ns = g_cur_ns;
    g_cur_ns = alias; /* non-NULL: this whole subtree belongs to the namespace */
    while (p_peek(&p)->kind != TK_EOF) {
        Token *t = p_peek(&p);
        if (t->kind == TK_IMPORT) {
            p_next(&p);
            Token *str = p_peek(&p);
            if (str->kind == TK_TEXT_LIT) {
                p_next(&p);
                char *joined = join_path(path, str->text);
                /* stage-2.2: optional `as Namespace` */
                const char *alias_name = NULL;
                Token alias_tok; memset(&alias_tok, 0, sizeof alias_tok);
                if (p_peek(&p)->kind == TK_AS) {
                    p_next(&p);
                    Token *an = p_peek(&p);
                    if (an->kind == TK_IDENT) {
                        p_next(&p);
                        alias_tok = *an;
                        if (g_cur_ns)
                            p_err(&p, an, "nested namespaced imports are not supported yet");
                        else
                            alias_name = an->text;
                    } else p_err(&p, an, "expected a namespace name after 'as'");
                }
                if (alias_name && find_alias(alias_name)) {
                    diag(alias_tok.file, alias_tok.line, alias_tok.col,
                         "duplicate namespace name '%s' (each namespace name may be used by only one import)", alias_name);
                    alias_name = NULL; /* still parse the file, as a plain merge */
                }
                parse_program_file(joined, str->file, str->line, str->col, alias_name);
                if (alias_name) {
                    AliasDecl *ad = xmalloc(sizeof *ad); memset(ad, 0, sizeof *ad);
                    ad->alias = (char*)alias_name; ad->tok = alias_tok;
                    if (!g_aliases) g_aliases = ad; else g_aliases_tail->next = ad; g_aliases_tail = ad;
                }
            } else p_err(&p, str, "expected a quoted file path after 'import'");
            continue;
        }
        if (t->kind != TK_MAKE) {
            p_err(&p, t, "expected 'make', 'import', or end of file at top level");
            p_next(&p); continue;
        }
        p_next(&p); /* make */
        Token *what = p_peek(&p);
        if (what->kind == TK_EXTERN) { p_next(&p); what = p_peek(&p); just_extern = 1; }
        else if (what->kind == TK_IDENT && what->text && !strcmp(what->text, "extern")) { p_next(&p); what = p_peek(&p); just_extern = 1; }
        if (what->kind == TK_STRUCT) {
            p_next(&p);
            StructDecl *sd = xmalloc(sizeof *sd); memset(sd,0,sizeof *sd); sd->tok = *what; sd->ns = g_cur_ns;
            Token *nm = p_peek(&p);
            if (nm->kind == TK_IDENT) {
                p_next(&p);
                sd->name = g_cur_ns ? xasprintf("%s.%s", g_cur_ns, nm->text) : nm->text;
                sd->tok = *nm;
            }
            else { p_err(&p, nm, "expected a struct name after 'make struct'"); sd->name = xstrdup("_"); }
            p_expect(&p, TK_LBRACE, "'{' to start the struct fields");
            int fcap = 0;
            while (p_peek(&p)->kind != TK_RBRACE && p_peek(&p)->kind != TK_EOF) {
                Token *fnm = p_peek(&p);
                if (fnm->kind != TK_IDENT) { p_err(&p, fnm, "expected a field name in struct '%s'", sd->name); p_next(&p); continue; }
                p_next(&p);
                p_expect(&p, TK_COLON, "':' and a type for the struct field");
                Type ft = parse_type(&p);
                if (sd->nfields == fcap) { fcap = fcap ? fcap*2 : 4; sd->fnames = xrealloc(sd->fnames, fcap*sizeof(char*)); sd->ftypes = xrealloc(sd->ftypes, fcap*sizeof(Type)); }
                sd->fnames[sd->nfields] = fnm->text;
                sd->ftypes[sd->nfields] = ft;
                sd->nfields++;
                p_accept(&p, TK_COMMA);
            }
            p_expect(&p, TK_RBRACE, "'}' to close the struct fields");
            if (find_struct(sd->name))
                diag(sd->tok.file, sd->tok.line, sd->tok.col, "duplicate struct '%s'", sd->name);
            else if (g_cur_ns) {
                if (!g_ns_structs) g_ns_structs = sd; else g_ns_structs_tail->next = sd; g_ns_structs_tail = sd;
            } else {
                if (!g_structs) g_structs = sd; else g_structs_tail->next = sd; g_structs_tail = sd;
            }
            continue;
        }
        if (what->kind == TK_CONSTANT) {
            p_next(&p);
            Const *c = xmalloc(sizeof *c); memset(c,0,sizeof *c); c->tok = *what; c->ns = g_cur_ns;
            Token *nm = p_peek(&p);
            if (nm->kind == TK_IDENT) { p_next(&p); c->name = nm->text; c->tok = *nm; }
            else { p_err(&p, nm, "expected a constant name after 'make constant'"); c->name = xstrdup("_"); }
            p_expect(&p, TK_COLON, "':' and a type for the constant");
            c->type = parse_type(&p);
            p_expect(&p, TK_ASSIGN, "'=' and a literal value for the constant");
            c->value = parse_expr(&p);
            if (g_cur_ns) {
                if (!g_ns_consts) g_ns_consts = c; else g_ns_consts_tail->next = c; g_ns_consts_tail = c;
            } else {
                if (!g_consts) g_consts = c; else g_consts_tail->next = c; g_consts_tail = c;
            }
            continue;
        }
        if (what->kind == TK_MAIN) {
            p_next(&p);
            p_expect(&p, TK_FUNCTION, "'function' after 'make main'");
            if (g_cur_ns) {
                p_err(&p, what, "a namespaced import cannot declare 'make main function' (only the importing program has an entry point)");
                parse_block(&p); /* still parse the body so syntax errors surface */
                continue;
            }
            Func *fn = xmalloc(sizeof *fn); memset(fn,0,sizeof *fn);
            fn->name = xstrdup("main"); fn->is_main = 1; fn->tok = *what;
            fn->ret = mk_type(T_NOTHING);
            fn->body = parse_block(&p);
            if (!g_funcs) g_funcs = fn; else g_funcs_tail->next = fn; g_funcs_tail = fn;
            continue;
        }
        if (what->kind == TK_FUNCTION) {
            p_next(&p);
            Func *fn = xmalloc(sizeof *fn); memset(fn,0,sizeof *fn); fn->is_extern = just_extern; just_extern = 0; fn->ret = mk_type(T_NOTHING);
            Token *nm = p_peek(&p);
            if (nm->kind == TK_IDENT) { p_next(&p); fn->name = nm->text; fn->tok = *nm; }
            else { p_err(&p, nm, "expected a function name after 'make function'"); fn->name = xstrdup("_anon"); fn->tok = *nm; }
            p_expect(&p, TK_LPAREN, "'(' before the parameter list");
            int cap = 0;
            if (p_peek(&p)->kind != TK_RPAREN) {
                for (;;) {
                    Param pr; memset(&pr,0,sizeof pr);
                    Token *pn = p_peek(&p);
                    if (pn->kind == TK_IDENT) { p_next(&p); pr.name = pn->text; pr.tok = *pn; }
                    else { p_err(&p, pn, "expected a parameter name"); pr.name = xstrdup("_"); pr.tok = *pn; }
                    p_expect(&p, TK_COLON, "':' and a type for the parameter");
                    pr.type = parse_type(&p);
                    if (fn->nparams == cap) { cap = cap ? cap*2 : 4; fn->params = xrealloc(fn->params, cap*sizeof(Param)); }
                    fn->params[fn->nparams++] = pr;
                    if (!p_accept(&p, TK_COMMA)) break;
                }
            }
            p_expect(&p, TK_RPAREN, "')' after the parameter list");
            p_expect(&p, TK_ARROW, "'->' and a return type (use '-> nothing' for no return value)");
            fn->ret = parse_type(&p);
            fn->body = parse_block(&p);
            fn->ns = g_cur_ns;
            if (g_cur_ns) {
                if (!g_ns_funcs) g_ns_funcs = fn; else g_ns_funcs_tail->next = fn; g_ns_funcs_tail = fn;
            } else {
                if (!g_funcs) g_funcs = fn; else g_funcs_tail->next = fn; g_funcs_tail = fn;
            }
            continue;
        }
        p_err(&p, what, "expected 'constant', 'function', or 'main' after 'make'");
        p_next(&p);
    }
    g_cur_ns = saved_ns;
    g_isp_n--;
}

/* ---------- checker ---------- */
typedef struct Sym {
    char *name; Type type; int init, moved, is_const, depth;
    Token tok; struct Sym *next;
} Sym;
static Sym *g_syms = NULL;
static int g_depth = 0, g_loop_depth = 0;
static Func *g_cur_fn = NULL;
static char *g_input_path = NULL;

static Sym *sym_lookup(const char *name) {
    for (Sym *s = g_syms; s; s = s->next) if (!strcmp(s->name, name)) return s;
    return NULL;
}
static Sym *sym_new(const char *name, Type type, Token tok) {
    if (type.kind == T_LIST) { /* reported by caller via check_type_supported */ }
    for (Sym *s = g_syms; s; s = s->next)
        if (s->depth == g_depth && !strcmp(s->name, name)) {
            diag(tok.file, tok.line, tok.col, "duplicate declaration of '%s' in the same scope", name);
            break;
        }
    Sym *s = xmalloc(sizeof *s); memset(s,0,sizeof *s);
    s->name = xstrdup(name); s->type = type; s->tok = tok; s->depth = g_depth;
    s->next = g_syms; g_syms = s;
    return s;
}
typedef struct { Sym **syms; int *init, *moved; int n; } Snap;
static Snap snap_capture(void) {
    Snap sn; memset(&sn,0,sizeof sn);
    int cap = 0;
    for (Sym *s = g_syms; s; s = s->next) {
        if (sn.n == cap) { cap = cap?cap*2:16; sn.syms = xrealloc(sn.syms,cap*sizeof(Sym*)); sn.init = xrealloc(sn.init,cap*sizeof(int)); sn.moved = xrealloc(sn.moved,cap*sizeof(int)); }
        sn.syms[sn.n] = s; sn.init[sn.n] = s->init; sn.moved[sn.n] = s->moved; sn.n++;
    }
    return sn;
}
static void snap_restore(const Snap *sn) {
    for (int i = 0; i < sn->n; i++) { sn->syms[i]->init = sn->init[i]; sn->syms[i]->moved = sn->moved[i]; }
}
static int snap_get(const Snap *sn, Sym *target, int *init, int *moved) {
    for (int i = 0; i < sn->n; i++) if (sn->syms[i] == target) { *init = sn->init[i]; *moved = sn->moved[i]; return 1; }
    return 0;
}

static void check_type_supported(Type t, Token *tok, const char *what, int allow_nothing) {
    Type inner = t;
    while (inner.kind == T_LIST) inner = *inner.elemp;
    if (inner.kind == T_STRUCT && !find_struct(inner.sname)) {
        diag(tok->file, tok->line, tok->col, "unknown struct type '%s' for %s", inner.sname, what);
        return;
    }
    if (t.kind == T_LIST) {
        if (type_list_depth(t) > 2)
            diag(tok->file, tok->line, tok->col, "lists nested more than 2 deep are not supported yet: %s cannot use it", what);
        else if (type_innermost(t) == T_NOTHING)
            diag(tok->file, tok->line, tok->col, "a list cannot hold 'nothing' values: %s", what);
        else if (type_innermost(t) == T_ERROR)
            diag(tok->file, tok->line, tok->col, "invalid element type in list for %s", what);
    }
    else if (t.kind == T_NOTHING && !allow_nothing)
        diag(tok->file, tok->line, tok->col, "'%s' cannot have type 'nothing'", what);
    else if (t.kind == T_ERROR)
        diag(tok->file, tok->line, tok->col, "invalid type for %s", what);
}
static int whole_lit_fits(int64_t v, int kind) {
    if (kind == T_BYTE) return v >= 0 && v <= 255;
    if (kind == T_SMALL) return v >= INT32_MIN && v <= INT32_MAX;
    return 1;
}
/* returns 1 if actual may be used where expected is required (no implicit
   conversions, except a fitting whole literal narrowing to small/byte or
   widening to a fraction literal position). */
static int type_compatible(Type expected, Type actual, Expr *node, Token *tok) {
    if (actual.kind == T_ERROR || expected.kind == T_ERROR) return 0;
    if (type_equal(expected, actual)) return 1;
    if (node && node->kind == E_WHOLE_LIT) {
        if (expected.kind == T_FRACTION) return 1;
        if (type_is_int(expected.kind)) {
            if (whole_lit_fits(node->ival, expected.kind)) return 1;
            diag(tok->file, tok->line, tok->col, "literal %lld does not fit in %s", (long long)node->ival, type_name(expected));
            return 0;
        }
    }
    if (node && node->kind == E_UNOP && node->op == OP_NEG && node->left && node->left->kind == E_WHOLE_LIT) {
        if (type_is_int(expected.kind) && whole_lit_fits(-node->left->ival, expected.kind)) return 1;
    }
    diag(tok->file, tok->line, tok->col,
         "type mismatch: expected %s but got %s (Basalt has no implicit conversions; use an explicit 'as %s' cast or a builtin such as whole_to_text)",
         type_name(expected), type_name(actual), type_name(expected));
    return 0;
}
/* numeric pair resolution for binops; whole literals adapt to the other side */
static int numeric_pair_type(Type lt, Type rt, Expr *ln, Expr *rn, Token *tok, Type *out) {
    if (lt.kind == T_ERROR || rt.kind == T_ERROR) { *out = mk_type(T_ERROR); return 0; }
    if (lt.kind == rt.kind) { *out = lt; return 1; }
    if (ln && ln->kind == E_WHOLE_LIT && type_is_num(rt.kind)) {
        if (type_is_int(rt.kind) && !whole_lit_fits(ln->ival, rt.kind)) {
            diag(tok->file, tok->line, tok->col, "literal %lld does not fit in %s", (long long)ln->ival, type_name(rt)); return 0;
        }
        *out = rt; return 1;
    }
    if (rn && rn->kind == E_WHOLE_LIT && type_is_num(lt.kind)) {
        if (type_is_int(lt.kind) && !whole_lit_fits(rn->ival, lt.kind)) {
            diag(tok->file, tok->line, tok->col, "literal %lld does not fit in %s", (long long)rn->ival, type_name(lt)); return 0;
        }
        *out = lt; return 1;
    }
    diag(tok->file, tok->line, tok->col, "type mismatch: cannot combine %s with %s (no implicit conversions; cast explicitly with 'as')", type_name(lt), type_name(rt));
    *out = mk_type(T_ERROR); return 0;
}

static Type check_expr(Expr *e, int consume);
/* Expected-type context for list literals: g_expected is set only for the
   duration of one check_expr_expected call (save/restore discipline), so
   [] and [..] can take their element type from the surrounding context. */
static Type g_expected;
static Type check_expr_expected(Expr *e, int consume, Type expected) {
    Type saved = g_expected;
    g_expected = expected;
    Type r = check_expr(e, consume);
    g_expected = saved;
    return r;
}
static int type_owned_kind(int k) { return k == T_TEXT || k == T_LIST || k == T_STRUCT; }
static const struct { const char *name; int param; int ret; } BUILTINS[] = {
    {"text_length", T_TEXT, T_WHOLE},
    {"whole_to_text", T_WHOLE, T_TEXT},
    {"fraction_to_text", T_FRACTION, T_TEXT},
    {NULL, 0, 0}
};
static Type check_expr(Expr *e, int consume) {
    if (!e) return mk_type(T_ERROR);
    Type r = mk_type(T_ERROR);
    switch (e->kind) {
        case E_WHOLE_LIT: r = mk_type(T_WHOLE); break;
        case E_FRACTION_LIT: r = mk_type(T_FRACTION); break;
        case E_TEXT_LIT: r = mk_type(T_TEXT); break;
        case E_TRUTH_LIT: r = mk_type(T_TRUTH); break;
        case E_VAR: {
            if (e->ns) {
                /* stage-2.2: constants are NOT reachable through a namespace */
                const char *member = ns_bare_name(e->text);
                if (find_ns_const(e->ns, member))
                    diag(e->tok.file, e->tok.line, e->tok.col, "constant '%s' of namespaced import '%s' is not accessible yet (stage 2.2 supports functions and structs only)", member, e->ns);
                else if (find_ns_func(e->ns, member) || find_ns_struct(e->ns, member))
                    diag(e->tok.file, e->tok.line, e->tok.col, "'%s' is not a value (namespaced imports expose functions and structs: call the function or construct the struct)", e->text);
                else
                    diag(e->tok.file, e->tok.line, e->tok.col, "unknown member '%s' in namespace '%s'", member, e->ns);
                break;
            }
            Sym *s = sym_lookup(e->text);
            if (!s) { diag(e->tok.file, e->tok.line, e->tok.col, "unknown variable '%s'", e->text); break; }
            if (!s->init) diag(e->tok.file, e->tok.line, e->tok.col, "variable '%s' is used before it has been assigned a value", e->text);
            if (s->moved) diag(e->tok.file, e->tok.line, e->tok.col, "variable '%s' is used after it was moved (assignment/pass/return moved it); assign it a new value first", e->text);
            r = s->type;
            if (consume && type_owned_kind(r.kind) && !s->moved) {
                if (s->is_const) diag(e->tok.file, e->tok.line, e->tok.col, "cannot move constant '%s'", e->text);
                s->moved = 1;
            }
            break;
        }
        case E_CALL: {
            /* stage-1a text/host builtins (all borrow their text arguments) */
            {
                const char *nm = e->text;
                int is_byte_at = !strcmp(nm, "byte_at"), is_tob = !strcmp(nm, "text_of_byte");
                int is_slice = !strcmp(nm, "text_slice"), is_read = !strcmp(nm, "read_file");
                int is_write = !strcmp(nm, "write_file"), is_ac = !strcmp(nm, "arg_count");
                int is_aa = !strcmp(nm, "arg_at");
                int is_exit = !strcmp(nm, "exit_with");
                if (is_byte_at || is_tob || is_slice || is_read || is_write || is_ac || is_aa || is_exit) {
                    int want = (is_tob || is_read || is_aa || is_exit) ? 1 : (is_byte_at || is_write) ? 2 : is_slice ? 3 : 0;
                    if (e->nargs != want)
                        diag(e->tok.file, e->tok.line, e->tok.col, "function '%s' takes %d argument(s) but got %d", nm, want, e->nargs);
                    Type wt[3]; wt[0] = wt[1] = wt[2] = mk_type(T_ERROR);
                    if (is_byte_at) { wt[0] = mk_type(T_TEXT); wt[1] = mk_type(T_WHOLE); r = mk_type(T_WHOLE); }
                    else if (is_tob) { wt[0] = mk_type(T_WHOLE); r = mk_type(T_TEXT); }
                    else if (is_slice) { wt[0] = mk_type(T_TEXT); wt[1] = mk_type(T_WHOLE); wt[2] = mk_type(T_WHOLE); r = mk_type(T_TEXT); }
                    else if (is_read) { wt[0] = mk_type(T_TEXT); r = mk_type(T_TEXT); }
                    else if (is_write) { wt[0] = mk_type(T_TEXT); wt[1] = mk_type(T_TEXT); r = mk_type(T_NOTHING); }
                    else if (is_ac) { r = mk_type(T_WHOLE); }
                    else if (is_aa) { wt[0] = mk_type(T_WHOLE); r = mk_type(T_TEXT); }
                    else if (is_exit) { wt[0] = mk_type(T_WHOLE); r = mk_type(T_NOTHING); }
                    for (int i = 0; i < e->nargs; i++) {
                        if (i < want) {
                            Type at = check_expr_expected(e->args[i], 0, wt[i]);
                            if (at.kind != T_ERROR) type_compatible(wt[i], at, e->args[i], &e->args[i]->tok);
                        } else check_expr(e->args[i], 0);
                    }
                    break;
                }
            }
            /* polymorphic list builtins (element type comes from the list) */
            int is_len = !strcmp(e->text, "list_length");
            int is_get = !strcmp(e->text, "list_get");
            int is_push = !strcmp(e->text, "list_push");
            int is_clone = !strcmp(e->text, "list_clone");
            if (is_len || is_get || is_push || is_clone) {
                int want = (is_len || is_clone) ? 1 : 2;
                if (e->nargs != want)
                    diag(e->tok.file, e->tok.line, e->tok.col, "function '%s' takes %d argument(s) but got %d", e->text, want, e->nargs);
                Type elem = mk_type(T_ERROR);
                Type lt_all = mk_type(T_ERROR);
                if (e->nargs >= 1) {
                    Type lt = check_expr(e->args[0], 0);
                    lt_all = lt;
                    if (lt.kind == T_LIST) elem = *lt.elemp;
                    else if (lt.kind != T_ERROR)
                        diag(e->tok.file, e->tok.line, e->tok.col, "'%s' needs a list as its first argument but got %s", e->text, type_name(lt));
                }
                if (is_len) {
                    r = mk_type(T_WHOLE);
                } else if (is_clone) {
                    r = lt_all;
                } else if (is_get) {
                    r = elem;
                    if (e->nargs >= 2) {
                        Type it = check_expr_expected(e->args[1], 0, mk_type(T_WHOLE));
                        if (it.kind != T_ERROR) type_compatible(mk_type(T_WHOLE), it, e->args[1], &e->args[1]->tok);
                    }
                } else { /* list_push */
                    if (e->nargs >= 1 && e->args[0]->kind != E_VAR)
                        diag(e->tok.file, e->tok.line, e->tok.col, "list_push needs a list variable as its first argument (it appends in place)");
                    if (e->nargs >= 2 && elem.kind != T_ERROR) {
                        Type vt = check_expr_expected(e->args[1], elem.kind == T_TEXT, elem);
                        if (vt.kind != T_ERROR) type_compatible(elem, vt, e->args[1], &e->args[1]->tok);
                    } else if (e->nargs >= 2) {
                        check_expr(e->args[1], 0);
                    }
                    r = mk_type(T_NOTHING);
                }
                for (int i = want; i < e->nargs; i++) check_expr(e->args[i], 0);
                break;
            }
            int bi = -1;
            for (int i = 0; BUILTINS[i].name; i++) if (!strcmp(e->text, BUILTINS[i].name)) bi = i;
            Func *fn = NULL;
            if (e->ns) {
                /* namespaced call: resolves ONLY against that import's functions */
                fn = find_ns_func(e->ns, ns_bare_name(e->text));
                if (!fn) {
                    if (find_ns_const(e->ns, ns_bare_name(e->text)))
                        diag(e->tok.file, e->tok.line, e->tok.col, "constant '%s' of namespaced import '%s' is not accessible yet (stage 2.2 supports functions and structs only)", ns_bare_name(e->text), e->ns);
                    else
                        diag(e->tok.file, e->tok.line, e->tok.col, "namespace '%s' has no function '%s'", e->ns, ns_bare_name(e->text));
                    for (int i = 0; i < e->nargs; i++) check_expr(e->args[i], 0);
                    break;
                }
            } else if (bi < 0) {
                for (Func *f = g_funcs; f; f = f->next) if (!strcmp(f->name, e->text) && !f->is_main) { fn = f; break; }
                if (!fn && g_cur_fn && g_cur_fn->ns)
                    fn = find_ns_func(g_cur_fn->ns, e->text); /* bare call inside a namespaced import */
                if (!fn) {
                    int ismain = 0;
                    for (Func *f = g_funcs; f; f = f->next) if (!strcmp(f->name, e->text) && f->is_main) ismain = 1;
                    if (ismain) diag(e->tok.file, e->tok.line, e->tok.col, "'main' is the entry point and cannot be called");
                    else diag(e->tok.file, e->tok.line, e->tok.col, "unknown function '%s'", e->text);
                    for (int i = 0; i < e->nargs; i++) check_expr(e->args[i], 0);
                    break;
                }
            }
            int want_n = (bi >= 0) ? 1 : fn->nparams;
            Type want_t = (bi >= 0) ? mk_type(BUILTINS[bi].param) : mk_type(T_ERROR);
            if (e->nargs != want_n)
                diag(e->tok.file, e->tok.line, e->tok.col, "function '%s' takes %d argument(s) but got %d", e->text, want_n, e->nargs);
            for (int i = 0; i < e->nargs; i++) {
                Type pt = want_t;
                if (bi < 0 && i < fn->nparams) pt = fn->params[i].type;
                int consume_arg = (bi == 0) ? 0 : type_owned_kind(pt.kind); /* text_length borrows */
                Type at = check_expr_expected(e->args[i], consume_arg, pt);
                if (i < want_n && pt.kind != T_ERROR && at.kind != T_ERROR)
                    type_compatible(pt, at, e->args[i], &e->args[i]->tok);
            }
            r = (bi >= 0) ? mk_type(BUILTINS[bi].ret) : fn->ret;
            break;
        }
        case E_UNOP: {
            Type ot = check_expr_expected(e->left, 0, mk_type(T_ERROR));
            if (e->op == OP_NOT) {
                if (ot.kind != T_TRUTH && ot.kind != T_ERROR)
                    diag(e->tok.file, e->tok.line, e->tok.col, "'not' needs a truth value but got %s", type_name(ot));
                r = mk_type(T_TRUTH);
            } else {
                if (!type_is_num(ot.kind) && ot.kind != T_ERROR)
                    diag(e->tok.file, e->tok.line, e->tok.col, "unary '-' needs a number but got %s", type_name(ot));
                r = ot;
            }
            break;
        }
        case E_CAST: {
            Type ot = check_expr_expected(e->left, consume, e->cast_type);
            check_type_supported(e->cast_type, &e->tok, "a cast", 0);
            if (e->cast_type.kind == T_STRUCT || ot.kind == T_STRUCT)
                diag(e->tok.file, e->tok.line, e->tok.col, "cannot cast struct values (construct them with a struct literal)");
            else if (e->cast_type.kind == T_LIST || ot.kind == T_LIST)
                diag(e->tok.file, e->tok.line, e->tok.col, "cannot cast list values (lists are built with [ ... ] and list_push)");
            else if (e->cast_type.kind == T_TEXT && ot.kind != T_TEXT && ot.kind != T_ERROR)
                diag(e->tok.file, e->tok.line, e->tok.col, "cannot cast %s to text (use whole_to_text or fraction_to_text)", type_name(ot));
            else if (ot.kind == T_TEXT && e->cast_type.kind != T_TEXT && e->cast_type.kind != T_ERROR)
                diag(e->tok.file, e->tok.line, e->tok.col, "cannot cast text to %s", type_name(e->cast_type));
            else if (!(type_is_num(ot.kind) || ot.kind == T_ERROR ||
                       (ot.kind == T_TEXT && e->cast_type.kind == T_TEXT)) ||
                     !(type_is_num(e->cast_type.kind) || e->cast_type.kind == T_TEXT || e->cast_type.kind == T_ERROR))
                diag(e->tok.file, e->tok.line, e->tok.col, "cannot cast %s to %s (casts work between numeric types)", type_name(ot), type_name(e->cast_type));
            r = e->cast_type;
            break;
        }
        case E_BINOP: {
            if (e->op == OP_AND || e->op == OP_OR) {
                Type lt = check_expr_expected(e->left, 0, mk_type(T_ERROR)), rt = check_expr_expected(e->right, 0, mk_type(T_ERROR));
                if ((lt.kind != T_TRUTH && lt.kind != T_ERROR) || (rt.kind != T_TRUTH && rt.kind != T_ERROR))
                    diag(e->tok.file, e->tok.line, e->tok.col, "'%s' needs truth values on both sides but got %s and %s",
                         e->op == OP_AND ? "and" : "or", type_name(lt), type_name(rt));
                r = mk_type(T_TRUTH); break;
            }
            int is_add = (e->op == OP_ADD);
            Type lt = check_expr_expected(e->left, is_add, mk_type(T_ERROR));
            Type rt = check_expr_expected(e->right, is_add, mk_type(T_ERROR));
            Type pair; 
            if (e->op == OP_EQ || e->op == OP_NE) {
                if (lt.kind == T_LIST || rt.kind == T_LIST)
                    diag(e->tok.file, e->tok.line, e->tok.col, "lists cannot be compared with %s (compare list_length values or elements instead)", e->tok.text);
                else if (lt.kind == T_TEXT && rt.kind == T_TEXT) r = mk_type(T_TRUTH);
                else if (lt.kind == T_TRUTH && rt.kind == T_TRUTH) r = mk_type(T_TRUTH);
                else if (numeric_pair_type(lt, rt, e->left, e->right, &e->tok, &pair)) r = mk_type(T_TRUTH);
                else r = mk_type(T_TRUTH);
                break;
            }
            if (e->op >= OP_LT && e->op <= OP_GE) {
                if (lt.kind == T_LIST || rt.kind == T_LIST)
                    diag(e->tok.file, e->tok.line, e->tok.col, "lists cannot be ordered with %s (compare list_length values or elements instead)", e->tok.text);
                else if (lt.kind == T_TEXT || rt.kind == T_TEXT)
                    diag(e->tok.file, e->tok.line, e->tok.col, "text values cannot be ordered with %s (only == and != compare text)", e->tok.text);
                else numeric_pair_type(lt, rt, e->left, e->right, &e->tok, &pair);
                r = mk_type(T_TRUTH); break;
            }
            /* arithmetic */
            if (is_add && lt.kind == T_TEXT && rt.kind == T_TEXT) { r = mk_type(T_TEXT); break; }
            if (lt.kind == T_LIST || rt.kind == T_LIST) {
                diag(e->tok.file, e->tok.line, e->tok.col, "cannot use '%s' on %s and %s (lists are built with [ ... ] and list_push, not operators)", e->tok.text, type_name(lt), type_name(rt));
                r = mk_type(T_ERROR); break;
            }
            if (lt.kind == T_TEXT || rt.kind == T_TEXT) {
                diag(e->tok.file, e->tok.line, e->tok.col, "cannot use '%s' on %s and %s (text only supports '+')", e->tok.text, type_name(lt), type_name(rt));
                r = mk_type(T_ERROR); break;
            }
            if (e->op == OP_MOD && (lt.kind == T_FRACTION || rt.kind == T_FRACTION)) {
                diag(e->tok.file, e->tok.line, e->tok.col, "'%%' needs whole numbers, not fraction");
                r = lt; break;
            }
            if (numeric_pair_type(lt, rt, e->left, e->right, &e->tok, &pair)) r = pair;
            if ((e->op == OP_DIV || e->op == OP_MOD)) {
                Expr *rv = e->right;
                if (rv->kind == E_WHOLE_LIT && rv->ival == 0)
                    diag(rv->tok.file, rv->tok.line, rv->tok.col, "division by zero");
                if (rv->kind == E_FRACTION_LIT && rv->fval == 0.0)
                    diag(rv->tok.file, rv->tok.line, rv->tok.col, "division by zero");
            }
            break;
        }
        case E_LIST_LIT: {
            Type elem = mk_type(T_ERROR);
            if (g_expected.kind == T_LIST) elem = *g_expected.elemp;
            for (int i = 0; i < e->nargs; i++) {
                Type et = check_expr_expected(e->args[i], 1, elem);
                if (elem.kind == T_ERROR) elem = et;
                else if (et.kind != T_ERROR) type_compatible(elem, et, e->args[i], &e->args[i]->tok);
            }
            if (e->nargs == 0 && g_expected.kind != T_LIST)
                diag(e->tok.file, e->tok.line, e->tok.col, "empty list literal [] needs a list type from context (e.g. let xs: list of whole = [])");
            if (!type_valid_deep(mk_list(elem)))
                diag(e->tok.file, e->tok.line, e->tok.col, "lists cannot hold %s values", type_name(elem));
            r = mk_list(elem);
            break;
        }
        case E_STRUCT_LIT: {
            StructDecl *sd = find_struct(e->text);
            if (!sd) {
                if (e->ns)
                    diag(e->tok.file, e->tok.line, e->tok.col, "namespace '%s' has no struct '%s'", e->ns, ns_bare_name(e->text));
                else
                    diag(e->tok.file, e->tok.line, e->tok.col, "unknown struct '%s'", e->text);
                r = mk_type(T_ERROR);
                break;
            }
            for (int i = 0; i < e->nargs; i++) {
                int fi = -1;
                for (int j = 0; j < sd->nfields; j++) if (!strcmp(sd->fnames[j], e->fields[i])) fi = j;
                for (int j = 0; j < i; j++) if (!strcmp(e->fields[j], e->fields[i]))
                    diag(e->args[i]->tok.file, e->args[i]->tok.line, e->args[i]->tok.col, "duplicate field '%s' in struct literal", e->fields[i]);
                if (fi < 0) {
                    diag(e->args[i]->tok.file, e->args[i]->tok.line, e->args[i]->tok.col, "struct '%s' has no field '%s'", sd->name, e->fields[i]);
                    check_expr(e->args[i], 0);
                    continue;
                }
                Type ft = sd->ftypes[fi];
                Type at = check_expr_expected(e->args[i], type_owned_kind(ft.kind), ft);
                if (at.kind != T_ERROR) type_compatible(ft, at, e->args[i], &e->args[i]->tok);
            }
            for (int j = 0; j < sd->nfields; j++) {
                int found = 0;
                for (int i = 0; i < e->nargs; i++) if (!strcmp(e->fields[i], sd->fnames[j])) found = 1;
                if (!found)
                    diag(e->tok.file, e->tok.line, e->tok.col, "struct literal for '%s' is missing field '%s'", sd->name, sd->fnames[j]);
            }
            r = mk_struct(sd->name);
            break;
        }
        case E_FIELD: {
            Type lt = check_expr_expected(e->left, 0, mk_type(T_ERROR));
            if (lt.kind == T_STRUCT) {
                StructDecl *sd = find_struct(lt.sname);
                int fi = -1;
                if (sd) for (int j = 0; j < sd->nfields; j++) if (!strcmp(sd->fnames[j], e->text)) fi = j;
                if (fi >= 0) r = sd->ftypes[fi];
                else {
                    diag(e->tok.file, e->tok.line, e->tok.col, "struct '%s' has no field '%s'", lt.sname, e->text);
                    r = mk_type(T_ERROR);
                }
            } else {
                if (lt.kind != T_ERROR)
                    diag(e->tok.file, e->tok.line, e->tok.col, "cannot access a field on a %s value (only structs have fields)", type_name(lt));
                r = mk_type(T_ERROR);
            }
            break;
        }
        case E_INDEX: {
            Type lt = check_expr_expected(e->left, 0, mk_type(T_ERROR));
            Type it = check_expr_expected(e->right, 0, mk_type(T_WHOLE));
            if (it.kind != T_ERROR) type_compatible(mk_type(T_WHOLE), it, e->right, &e->right->tok);
            if (lt.kind == T_LIST) r = *lt.elemp;
            else {
                if (lt.kind != T_ERROR)
                    diag(e->tok.file, e->tok.line, e->tok.col, "cannot index a %s value (only lists can be indexed)", type_name(lt));
                r = mk_type(T_ERROR);
            }
            break;
        }
    }
    e->resolved = r;
    return r;
}

static int stmt_returns(Stmt *s);
static int list_returns(Stmt *list) {
    for (Stmt *s = list; s; s = s->next) if (stmt_returns(s)) return 1;
    return 0;
}
static int stmt_returns(Stmt *s) {
    if (!s) return 0;
    if (s->kind == S_RETURN) return 1;
    if (s->kind == S_IF && s->else_body) return list_returns(s->body) && list_returns(s->else_body);
    return 0;
}
static void check_stmt(Stmt *s);
static void check_block(Stmt *list) {
    g_depth++;
    Sym *saved = g_syms;
    for (Stmt *s = list; s; s = s->next) {
        check_stmt(s);
        if (stmt_returns(s)) break; /* rest is unreachable; do not check it */
    }
    g_syms = saved;
    g_depth--;
}
static void check_stmt(Stmt *s) {
    switch (s->kind) {
        case S_LET: {
            check_type_supported(s->type, &s->tok, "variable '" , 0);
            /* duplicate pre-check (declare() also checks) */
            Type it = mk_type(T_ERROR);
            if (s->expr) {
                it = check_expr_expected(s->expr, 1, s->type);
                if (it.kind != T_ERROR) type_compatible(s->type, it, s->expr, &s->tok);
            }
            Sym *sym = sym_new(s->name, s->type, s->tok);
            sym->init = (s->expr != NULL);
            sym->moved = 0;
            break;
        }
        case S_ASSIGN: {
            Sym *target = sym_lookup(s->name);
            if (!target) {
                diag(s->tok.file, s->tok.line, s->tok.col, "assignment to unknown variable '%s'", s->name);
                check_expr(s->expr, 0); break;
            }
            if (target->is_const) {
                diag(s->tok.file, s->tok.line, s->tok.col, "cannot assign to constant '%s'", s->name);
                check_expr(s->expr, 0); break;
            }
            int self_assign = (s->expr && s->expr->kind == E_VAR && !strcmp(s->expr->text, s->name));
            Type it = check_expr_expected(s->expr, self_assign ? 0 : 1, target->type);
            if (it.kind != T_ERROR) type_compatible(target->type, it, s->expr, &s->tok);
            target->init = 1; target->moved = 0;
            break;
        }
        case S_INDEX_ASSIGN: {
            Sym *target = sym_lookup(s->name);
            if (!target) {
                diag(s->tok.file, s->tok.line, s->tok.col, "index assignment to unknown variable '%s'", s->name);
                check_expr(s->expr, 0); check_expr(s->expr2, 0); break;
            }
            if (target->is_const) {
                diag(s->tok.file, s->tok.line, s->tok.col, "cannot index-assign constant '%s'", s->name);
                check_expr(s->expr, 0); check_expr(s->expr2, 0); break;
            }
            if (!target->init)
                diag(s->tok.file, s->tok.line, s->tok.col, "variable '%s' is used before it has been assigned a value", s->name);
            if (target->moved)
                diag(s->tok.file, s->tok.line, s->tok.col, "variable '%s' is used after it was moved; assign it a new value first", s->name);
            if (target->type.kind != T_LIST) {
                diag(s->tok.file, s->tok.line, s->tok.col, "cannot index-assign a %s value (only lists can be indexed)", type_name(target->type));
                check_expr(s->expr, 0); check_expr(s->expr2, 0); break;
            }
            Type elem = *target->type.elemp;
            Type it = check_expr_expected(s->expr, 0, mk_type(T_WHOLE));
            if (it.kind != T_ERROR) type_compatible(mk_type(T_WHOLE), it, s->expr, &s->expr->tok);
            Type vt = check_expr_expected(s->expr2, elem.kind == T_TEXT, elem);
            if (vt.kind != T_ERROR) type_compatible(elem, vt, s->expr2, &s->tok);
            break;
        }
        case S_FIELD_ASSIGN: {
            Sym *target = sym_lookup(s->name);
            if (!target) {
                diag(s->tok.file, s->tok.line, s->tok.col, "field assignment to unknown variable '%s'", s->name);
                check_expr(s->expr, 0); break;
            }
            if (target->is_const) {
                diag(s->tok.file, s->tok.line, s->tok.col, "cannot field-assign constant '%s'", s->name);
                check_expr(s->expr, 0); break;
            }
            if (!target->init)
                diag(s->tok.file, s->tok.line, s->tok.col, "variable '%s' is used before it has been assigned a value", s->name);
            if (target->moved)
                diag(s->tok.file, s->tok.line, s->tok.col, "variable '%s' is used after it was moved; assign it a new value first", s->name);
            Type cur = target->type;
            for (int i = 0; i < s->npath; i++) {
                if (cur.kind != T_STRUCT) {
                    diag(s->tok.file, s->tok.line, s->tok.col, "cannot access a field on a %s value (only structs have fields)", type_name(cur));
                    cur = mk_type(T_ERROR);
                    break;
                }
                StructDecl *sd = find_struct(cur.sname);
                int fi = -1;
                if (sd) for (int j = 0; j < sd->nfields; j++) if (!strcmp(sd->fnames[j], s->path[i])) fi = j;
                if (fi < 0) {
                    diag(s->tok.file, s->tok.line, s->tok.col, "struct '%s' has no field '%s'", cur.sname, s->path[i]);
                    cur = mk_type(T_ERROR);
                    break;
                }
                cur = sd->ftypes[fi];
            }
            Type vt = check_expr_expected(s->expr, type_owned_kind(cur.kind), cur);
            if (vt.kind != T_ERROR && cur.kind != T_ERROR) type_compatible(cur, vt, s->expr, &s->tok);
            break;
        }
        case S_IF: {
            Type ct = check_expr(s->expr, 0);
            if (ct.kind != T_TRUTH && ct.kind != T_ERROR)
                diag(s->tok.file, s->tok.line, s->tok.col, "if condition must be truth but got %s", type_name(ct));
            Sym *head0 = g_syms;
            Snap before = snap_capture();
            check_block(s->body);
            Snap then_snap = snap_capture();
            g_syms = head0;
            snap_restore(&before);
            if (s->else_body) {
                check_block(s->else_body);
                Snap else_snap = snap_capture();
                g_syms = head0;
                for (int i = 0; i < before.n; i++) {
                    Sym *sy = before.syms[i];
                    int ti = before.init[i], tm = before.moved[i], ei = before.init[i], em = before.moved[i];
                    snap_get(&then_snap, sy, &ti, &tm);
                    snap_get(&else_snap, sy, &ei, &em);
                    sy->init = ti && ei;
                    sy->moved = tm || em;
                }
            } else if (list_returns(s->body)) {
                /* then-branch always returns: fallthrough keeps before-state */
                snap_restore(&before);
            } else {
                /* no else: init from before; moved = may-be-moved (dead) */
                for (int i = 0; i < before.n; i++) {
                    Sym *sy = before.syms[i];
                    int ti = before.init[i], tm = before.moved[i];
                    snap_get(&then_snap, sy, &ti, &tm);
                    sy->init = before.init[i];
                    sy->moved = before.moved[i] || tm;
                }
            }
            break;
        }
        case S_WHILE: {
            Type ct = check_expr(s->expr, 0);
            if (ct.kind != T_TRUTH && ct.kind != T_ERROR)
                diag(s->tok.file, s->tok.line, s->tok.col, "while condition must be truth but got %s", type_name(ct));
            Sym *head0 = g_syms;
            Snap before = snap_capture();
            g_loop_depth++;
            check_block(s->body);
            g_loop_depth--;
            Snap after = snap_capture();
            for (int i = 0; i < before.n; i++) {
                Sym *sy = before.syms[i];
                int ai = before.init[i], am = before.moved[i];
                snap_get(&after, sy, &ai, &am);
                if (am && !before.moved[i] && type_owned_kind(sy->type.kind))
                    diag(s->tok.file, s->tok.line, s->tok.col,
                         "text variable '%s' is moved inside the loop body; it must be reassigned before the end of each iteration (a moved value cannot be moved again)", sy->name);
            }
            g_syms = head0;
            snap_restore(&before);
            /* may-be-moved inside the body = dead after the loop */
            for (int i = 0; i < before.n; i++) {
                int ai = before.init[i], am = before.moved[i];
                snap_get(&after, before.syms[i], &ai, &am);
                before.syms[i]->moved = before.moved[i] || am;
            }
            break;
        }
        case S_RETURN: {
            Type rt = g_cur_fn ? g_cur_fn->ret : mk_type(T_NOTHING);
            if (rt.kind == T_NOTHING) {
                if (s->expr) {
                    diag(s->tok.file, s->tok.line, s->tok.col, "a function returning nothing cannot return a value");
                    check_expr(s->expr, 0);
                }
            } else {
                if (!s->expr) diag(s->tok.file, s->tok.line, s->tok.col, "function must return a %s value", type_name(rt));
                else {
                    Type at = check_expr_expected(s->expr, type_owned_kind(rt.kind), rt);
                    if (at.kind != T_ERROR) type_compatible(rt, at, s->expr, &s->tok);
                }
            }
            break;
        }
        case S_PRINT: {
            Type pt = check_expr_expected(s->expr, 0, mk_type(T_ERROR));
            if (pt.kind == T_NOTHING)
                diag(s->tok.file, s->tok.line, s->tok.col, "cannot print a nothing value");
            else if (pt.kind == T_STRUCT)
                diag(s->tok.file, s->tok.line, s->tok.col, "cannot print a struct value (print its fields instead)");
            else if (pt.kind == T_LIST)
                diag(s->tok.file, s->tok.line, s->tok.col, "cannot print a list (print list_length(xs) or individual elements with xs[i])");
            break;
        }
        case S_BREAK:
            if (!g_loop_depth) diag(s->tok.file, s->tok.line, s->tok.col, "'break' outside a loop");
            break;
        case S_CONTINUE:
            if (!g_loop_depth) diag(s->tok.file, s->tok.line, s->tok.col, "'continue' outside a loop");
            break;
        case S_EXPR:
            check_expr(s->expr, 0);
            break;
    }
}
static int const_value_ok(Expr *e) {
    if (!e) return 0;
    if (e->kind == E_WHOLE_LIT || e->kind == E_FRACTION_LIT || e->kind == E_TRUTH_LIT) return 1;
    if (e->kind == E_UNOP && e->op == OP_NEG && e->left) return const_value_ok(e->left);
    if (e->kind == E_CAST && e->left) return const_value_ok(e->left);
    return 0;
}
static int struct_cycle_dfs(StructDecl *sd) {
    if (sd->state == 2) return 0;
    if (sd->state == 1) return 1;
    sd->state = 1;
    for (int i = 0; i < sd->nfields; i++) {
        Type it = sd->ftypes[i];
        while (it.kind == T_LIST) it = *it.elemp;
        if (it.kind == T_STRUCT) {
            StructDecl *sub = find_struct(it.sname);
            if (sub && struct_cycle_dfs(sub)) return 1;
        }
    }
    sd->state = 2;
    return 0;
}
static int fn_name_reserved(const char *n) {
    for (int i = 0; BUILTINS[i].name; i++) if (!strcmp(n, BUILTINS[i].name)) return 1;
    return !strcmp(n,"list_length") || !strcmp(n,"list_get") || !strcmp(n,"list_push")
        || !strcmp(n,"byte_at") || !strcmp(n,"text_of_byte") || !strcmp(n,"text_slice")
        || !strcmp(n,"read_file") || !strcmp(n,"write_file")
        || !strcmp(n,"arg_count") || !strcmp(n,"arg_at") || !strcmp(n,"exit_with")
        || !strcmp(n,"list_clone");
}
static void check_struct_decl(StructDecl *sd) {
    if (sd->nfields == 0)
        diag(sd->tok.file, sd->tok.line, sd->tok.col, "struct '%s' must declare at least one field", sd->name);
    for (int i = 0; i < sd->nfields; i++) {
        for (int j = 0; j < i; j++)
            if (!strcmp(sd->fnames[j], sd->fnames[i]))
                diag(sd->tok.file, sd->tok.line, sd->tok.col, "duplicate field '%s' in struct '%s'", sd->fnames[i], sd->name);
        check_type_supported(sd->ftypes[i], &sd->tok, "struct field", 0);
    }
    if (struct_cycle_dfs(sd))
        diag(sd->tok.file, sd->tok.line, sd->tok.col, "struct '%s' contains itself (directly or indirectly)", sd->name);
}
static void check_function_body(Func *f, Sym *base_syms) {
    g_cur_fn = f;
    check_type_supported(f->ret, &f->tok, "function return", 1);
    g_syms = base_syms;
    g_depth = 1; g_loop_depth = 0;
    if (!f->is_main) {
        for (int i = 0; i < f->nparams; i++) {
            check_type_supported(f->params[i].type, &f->params[i].tok, "parameter", 0);
            Sym *s = sym_new(f->params[i].name, f->params[i].type, f->params[i].tok);
            s->init = 1;
        }
    }
    check_block(f->body);
    if (!f->is_main && f->ret.kind != T_NOTHING && f->ret.kind != T_ERROR && !list_returns(f->body))
        diag(f->tok.file, f->tok.line, f->tok.col, "function '%s' can finish without returning a %s (every path must return)", f->name, type_name(f->ret));
    g_syms = base_syms; g_depth = 0;
}

static void check_program(void) {
    /* duplicate functions / builtins / mains */
    int mains = 0;
    for (Func *f = g_funcs; f; f = f->next) {
        if (f->is_main) {
            mains++;
            if (mains > 1) diag(f->tok.file, f->tok.line, f->tok.col, "duplicate 'make main function' (a program has exactly one entry point)");
            continue;
        }
        if (fn_name_reserved(f->name))
            diag(f->tok.file, f->tok.line, f->tok.col, "function name '%s' is reserved for a builtin", f->name);
        for (Func *g = f->next; g; g = g->next)
            if (!g->is_main && !strcmp(f->name, g->name))
                diag(g->tok.file, g->tok.line, g->tok.col, "duplicate function '%s'", g->name);
    }
    /* namespaced-import functions: reserved names and per-namespace duplicates */
    for (Func *f = g_ns_funcs; f; f = f->next) {
        if (fn_name_reserved(f->name))
            diag(f->tok.file, f->tok.line, f->tok.col, "function name '%s' is reserved for a builtin", f->name);
        for (Func *g = f->next; g; g = g->next)
            if (!strcmp(f->ns, g->ns) && !strcmp(f->name, g->name))
                diag(g->tok.file, g->tok.line, g->tok.col, "duplicate function '%s' in namespace '%s'", g->name, g->ns);
    }
    /* a namespace name must not shadow a global function or struct */
    for (AliasDecl *a = g_aliases; a; a = a->next) {
        const char *hit = find_global_func(a->alias) ? "function" : (find_struct(a->alias) ? "struct" : NULL);
        if (hit)
            diag(a->tok.file, a->tok.line, a->tok.col,
                 "namespace name '%s' collides with a global %s of the same name; rename one of them", a->alias, hit);
    }
    if (mains == 0)
        diag(g_input_path ? g_input_path : "<input>", 1, 1, "missing entry point: a Basalt program needs exactly one 'make main function { ... }'");
    /* struct declarations: fields well-formed, containment acyclic */
    for (StructDecl *sd = g_structs; sd; sd = sd->next) check_struct_decl(sd);
    for (StructDecl *sd = g_ns_structs; sd; sd = sd->next) check_struct_decl(sd);
    /* constants into global scope (depth 0) */
    g_depth = 0; g_syms = NULL;
    for (Const *c = g_consts; c; c = c->next) {
        if (c->type.kind != T_LIST && c->type.kind != T_TEXT && c->type.kind != T_NOTHING && c->type.kind != T_ERROR) {
            /* scalar constant: ok */
        } else if (c->type.kind == T_TEXT)
            diag(c->tok.file, c->tok.line, c->tok.col, "stage-0 constants must be whole/small/byte/fraction/truth; text constants are planned for a later stage");
        else if (c->type.kind == T_LIST)
            diag(c->tok.file, c->tok.line, c->tok.col, "list constants are not supported yet (stage 1a): build lists in code instead");
        else if (c->type.kind == T_NOTHING)
            diag(c->tok.file, c->tok.line, c->tok.col, "a constant cannot have type 'nothing'");
        if (!const_value_ok(c->value)) {
            diag(c->tok.file, c->tok.line, c->tok.col, "constant '%s' must be given a literal value in stage 0", c->name);
            c->value->resolved = c->type;
        } else {
            Type vt = check_expr(c->value, 0);
            if (vt.kind != T_ERROR) type_compatible(c->type, vt, c->value, &c->tok);
        }
        Sym *s = sym_new(c->name, c->type, c->tok);
        s->init = 1; s->is_const = 1;
    }
    /* namespaced-import constants: validated here, scoped to their namespace
     * (they are injected only while checking that namespace's functions) */
    for (Const *c = g_ns_consts; c; c = c->next) {
        for (Const *d = g_ns_consts; d != c; d = d->next)
            if (!strcmp(d->ns, c->ns) && !strcmp(d->name, c->name))
                diag(c->tok.file, c->tok.line, c->tok.col, "duplicate constant '%s' in namespace '%s'", c->name, c->ns);
        if (c->type.kind != T_LIST && c->type.kind != T_TEXT && c->type.kind != T_NOTHING && c->type.kind != T_ERROR) {
            /* scalar constant: ok */
        } else if (c->type.kind == T_TEXT)
            diag(c->tok.file, c->tok.line, c->tok.col, "stage-0 constants must be whole/small/byte/fraction/truth; text constants are planned for a later stage");
        else if (c->type.kind == T_LIST)
            diag(c->tok.file, c->tok.line, c->tok.col, "list constants are not supported yet (stage 1a): build lists in code instead");
        else if (c->type.kind == T_NOTHING)
            diag(c->tok.file, c->tok.line, c->tok.col, "a constant cannot have type 'nothing'");
        if (!const_value_ok(c->value)) {
            diag(c->tok.file, c->tok.line, c->tok.col, "constant '%s' must be given a literal value in stage 0", c->name);
            c->value->resolved = c->type;
        } else {
            Type vt = check_expr(c->value, 0);
            if (vt.kind != T_ERROR) type_compatible(c->type, vt, c->value, &c->tok);
        }
    }
    Sym *global_syms = g_syms;
    /* check every function body */
    for (Func *f = g_funcs; f; f = f->next)
        check_function_body(f, global_syms);
    /* namespaced-import function bodies: the file's own constants are in
     * scope inside them (merge model within the file) but leak nowhere else */
    for (Func *f = g_ns_funcs; f; f = f->next) {
        Sym *base = global_syms;
        for (Const *c = g_ns_consts; c; c = c->next) {
            if (!c->ns || strcmp(c->ns, f->ns)) continue;
            Sym *s = xmalloc(sizeof *s); memset(s,0,sizeof *s);
            s->name = xstrdup(c->name); s->type = c->type; s->tok = c->tok;
            s->depth = 0; s->init = 1; s->is_const = 1;
            s->next = base; base = s;
        }
        check_function_body(f, base);
    }
    g_cur_fn = NULL;
}

/* ---------- codegen ---------- */
typedef struct CGSym { char *name; Type type; int moved, depth; struct CGSym *next; } CGSym;
static CGSym *g_cg = NULL;
static int g_cg_depth = 0, g_cg_temp = 0;
static FILE *g_out = NULL;
static int g_wasm = 0; /* --wasm: Phase-A wasm32 (MVP) codegen instead of hosted C */
static int g_dump_tokens = 0; /* --tokens: print lexed tokens (stage-1b oracle) */
static int g_dump_ast = 0; /* --ast: print parsed AST dump (stage-1b oracle) */
static int g_check_only = 0; /* --check: print OK / ERROR <line> verdict (stage-1b oracle) */
static char *g_cg_mangle(const char *name) { return xasprintf("bsl_%s", name); }
static CGSym *cg_lookup(const char *name) {
    for (CGSym *s = g_cg; s; s = s->next) if (!strcmp(s->name, name)) return s;
    return NULL;
}
static CGSym *cg_declare(const char *name, Type type) {
    CGSym *s = xmalloc(sizeof *s); memset(s,0,sizeof *s);
    s->name = xstrdup(name); s->type = type; s->depth = g_cg_depth;
    s->next = g_cg; g_cg = s; return s;
}
typedef struct { CGSym **syms; int *moved; int n; } CGSnap;
static CGSnap cg_snap(void) {
    CGSnap sn; memset(&sn,0,sizeof sn); int cap = 0;
    for (CGSym *s = g_cg; s; s = s->next) {
        if (sn.n == cap) { cap = cap?cap*2:16; sn.syms = xrealloc(sn.syms,cap*sizeof(CGSym*)); sn.moved = xrealloc(sn.moved,cap*sizeof(int)); }
        sn.syms[sn.n] = s; sn.moved[sn.n] = s->moved; sn.n++;
    }
    return sn;
}
static void cg_snap_restore(const CGSnap *sn) {
    for (int i = 0; i < sn->n; i++) sn->syms[i]->moved = sn->moved[i];
}
static const char *list_elem_cap(int kind);
static const char *c_type(Type t) {
    switch (t.kind) {
        case T_WHOLE: return "int64_t"; case T_SMALL: return "int32_t"; case T_BYTE: return "uint8_t";
        case T_FRACTION: return "double"; case T_TRUTH: return "bool";        case T_TEXT: return "BasaltText";
        case T_STRUCT: {
            static char bufs[4][96]; static int ring = 0;
            char *b = bufs[ring++ & 3];
            snprintf(b, 64, "BasaltStruct_%s", c_struct_tag(t.sname));
            return b;
        }
        case T_LIST: {
            static char bufs[4][64]; static int ring = 0;
            char *b = bufs[ring++ & 3];
            if (t.elemp->kind == T_LIST) snprintf(b, 64, "BasaltListList%s", list_elem_cap(t.elemp->elemp->kind));
            else if (t.elemp->kind == T_STRUCT) snprintf(b, 64, "BasaltList%s", c_struct_tag(t.elemp->sname));
            else snprintf(b, 64, "BasaltList%s", list_elem_cap(t.elemp->kind));
            return b;
        }
        default: return "int64_t";
    }
}
static const char *list_elem_suffix(Type t) {
    if (t.kind == T_LIST) return xasprintf("list_%s", list_elem_suffix(*t.elemp));
    if (t.kind == T_STRUCT) return c_struct_tag(t.sname);
    switch (t.kind) {
        case T_WHOLE: return "whole"; case T_SMALL: return "small"; case T_BYTE: return "byte";
        case T_FRACTION: return "fraction"; case T_TRUTH: return "truth"; case T_TEXT: return "text";
        default: return "whole";
    }
}
static const char *list_elem_cap(int kind) {
    switch (kind) {
        case T_WHOLE: return "Whole"; case T_SMALL: return "Small"; case T_BYTE: return "Byte";
        case T_FRACTION: return "Fraction"; case T_TRUTH: return "Truth"; case T_TEXT: return "Text";
        default: return "Whole";
    }
}
static void cg_indent(int n) { for (int i = 0; i < n; i++) fputc(' ', g_out); }
static int g_ind = 0;
static char *c_escape_text(const char *s) {
    StrBuf sb; sb_init(&sb);
    for (const char *p = s; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '"') sb_add(&sb, "\\\"");
        else if (c == '\\') sb_add(&sb, "\\\\");
        else if (c == '\n') sb_add(&sb, "\\n");
        else if (c == '\t') sb_add(&sb, "\\t");
        else if (c == '\r') sb_add(&sb, "\\r");
        else if (c < 32 || c > 126) sb_addf(&sb, "\\x%02x", c);
        else sb_addn(&sb, p, 1);
    }
    return sb.buf;
}
static char *gen_expr(Expr *e, int consume);
static char *gen_expr(Expr *e, int consume) {
    StrBuf sb; sb_init(&sb);
    if (!e) { sb_add(&sb, "0"); return sb.buf; }
    switch (e->kind) {
        case E_WHOLE_LIT: sb_addf(&sb, "INT64_C(%lld)", (long long)e->ival); break;
        case E_FRACTION_LIT: {
            char tmp[64]; snprintf(tmp, sizeof tmp, "%.17g", e->fval);
            sb_add(&sb, tmp);
            if (!strchr(tmp, '.') && !strchr(tmp,'e') && !strchr(tmp,'E')) sb_add(&sb, ".0");
            break;
        }
        case E_TEXT_LIT: sb_addf(&sb, "basalt_text_from_c(\"%s\")", c_escape_text(e->text)); break;
        case E_TRUTH_LIT: sb_add(&sb, e->bval ? "true" : "false"); break;
        case E_VAR: {
            CGSym *s = cg_lookup(e->text);
            if (s) {
                sb_addf(&sb, "(%s)", g_cg_mangle(e->text));
                if (consume && type_owned_kind(e->resolved.kind)) s->moved = 1;
            } else if (g_cur_fn && g_cur_fn->ns && find_ns_const(g_cur_fn->ns, e->text))
                sb_addf(&sb, "BSL_CONST_%s_%s", g_cur_fn->ns, e->text); /* a namespaced-import constant macro */
            else sb_addf(&sb, "BSL_CONST_%s", e->text); /* a stage-0 constant macro */
            break;
        }
        case E_CALL: {
            if (!strcmp(e->text, "exit_with") && e->nargs >= 1) {
                char *a = gen_expr(e->args[0], 0);
                sb_addf(&sb, "basalt_exit_with(%s)", a); break;
            }
            if (!strcmp(e->text, "byte_at") && e->nargs >= 2) {
                char *a = gen_expr(e->args[0], 0); char *b = gen_expr(e->args[1], 0);
                sb_addf(&sb, "basalt_text_byte_at(%s, %s)", a, b); break;
            }
            if (!strcmp(e->text, "text_of_byte") && e->nargs >= 1) {
                char *a = gen_expr(e->args[0], 0);
                sb_addf(&sb, "basalt_text_of_byte(%s)", a); break;
            }
            if (!strcmp(e->text, "text_slice") && e->nargs >= 3) {
                char *a = gen_expr(e->args[0], 0); char *b = gen_expr(e->args[1], 0); char *c = gen_expr(e->args[2], 0);
                sb_addf(&sb, "basalt_text_slice(%s, %s, %s)", a, b, c); break;
            }
            if (!strcmp(e->text, "read_file") && e->nargs >= 1) {
                char *a = gen_expr(e->args[0], 0);
                sb_addf(&sb, "basalt_read_file(%s)", a); break;
            }
            if (!strcmp(e->text, "write_file") && e->nargs >= 2) {
                char *a = gen_expr(e->args[0], 0); char *b = gen_expr(e->args[1], 0);
                sb_addf(&sb, "basalt_write_file(%s, %s)", a, b); break;
            }
            if (!strcmp(e->text, "arg_count")) { sb_add(&sb, "basalt_arg_count()"); break; }
            if (!strcmp(e->text, "arg_at") && e->nargs >= 1) {
                char *a = gen_expr(e->args[0], 0);
                sb_addf(&sb, "basalt_arg_at(%s)", a); break;
            }
            if (!strcmp(e->text, "list_clone") && e->nargs >= 1) {
                char *a = gen_expr(e->args[0], 0);
                sb_addf(&sb, "basalt_list_%s_clone(%s)", list_elem_suffix(*e->args[0]->resolved.elemp), a);
                break;
            }
            if (!strcmp(e->text, "list_length") && e->nargs >= 1) {
                char *a = gen_expr(e->args[0], 0);
                sb_addf(&sb, "basalt_list_%s_length(%s)", list_elem_suffix(*e->args[0]->resolved.elemp), a);
                break;
            }
            if (!strcmp(e->text, "list_get") && e->nargs >= 2) {
                char *a = gen_expr(e->args[0], 0);
                char *b = gen_expr(e->args[1], 0);
                sb_addf(&sb, "basalt_list_%s_get(%s, %s)", list_elem_suffix(*e->args[0]->resolved.elemp), a, b);
                break;
            }
            if (!strcmp(e->text, "list_push") && e->nargs >= 2) {
                Type elem = *e->args[0]->resolved.elemp;
                char *a = gen_expr(e->args[0], 0);
                char *b = gen_expr(e->args[1], elem.kind == T_TEXT);
                sb_addf(&sb, "basalt_list_%s_push(&(%s), %s)", list_elem_suffix(elem), a, b);
                break;
            }
            const char *callee = NULL; int bi = -1;
            for (int i = 0; BUILTINS[i].name; i++) if (!strcmp(e->text, BUILTINS[i].name)) bi = i;
            Func *fn = NULL;
            if (bi >= 0) callee = (bi==0)?"basalt_text_length":(bi==1)?"basalt_whole_to_text":"basalt_fraction_to_text";
            else {
                if (e->ns) {
                    fn = find_ns_func(e->ns, ns_bare_name(e->text));
                } else {
                    for (Func *f = g_funcs; f; f = f->next) if (!strcmp(f->name, e->text) && !f->is_main) { fn = f; break; }
                    if (!fn && g_cur_fn && g_cur_fn->ns)
                        fn = find_ns_func(g_cur_fn->ns, e->text);
                }
                if (fn) callee = fn->ns ? xasprintf("bsl_ns_%s_fn_%s", fn->ns, fn->name) : xasprintf("bsl_fn_%s", fn->name);
                else callee = "bsl_fn_missing";
            }
            sb_addf(&sb, "%s(", callee);
            for (int i = 0; i < e->nargs; i++) {
                Type pt = mk_type(T_ERROR);
                if (bi >= 0) pt = mk_type(BUILTINS[bi].param);
                else if (fn && i < fn->nparams) pt = fn->params[i].type;
                char *a = gen_expr(e->args[i], (bi == 0) ? 0 : type_owned_kind(pt.kind)); /* text_length borrows */
                if (i) sb_add(&sb, ", ");
                sb_add(&sb, a);
            }
            sb_add(&sb, ")");
            break;
        }
        case E_UNOP: {
            char *inner = gen_expr(e->left, 0);
            if (e->op == OP_NOT) sb_addf(&sb, "(!%s)", inner);
            else sb_addf(&sb, "(-%s)", inner);
            break;
        }
        case E_CAST: {
            char *inner = gen_expr(e->left, consume);
            sb_addf(&sb, "((%s)%s)", c_type(e->cast_type), inner);
            break;
        }
        case E_BINOP: {
            int is_add = (e->op == OP_ADD);
            int text_add = is_add && e->resolved.kind == T_TEXT;
            int text_cmp = (e->op == OP_EQ || e->op == OP_NE) && e->left->resolved.kind == T_TEXT;
            char *l = gen_expr(e->left, text_add ? 1 : 0);
            char *r = gen_expr(e->right, text_add ? 1 : 0);
            if (text_add) sb_addf(&sb, "basalt_text_concat(%s, %s)", l, r);
            else if (text_cmp) sb_addf(&sb, e->op==OP_EQ ? "basalt_text_equal(%s, %s)" : "(!basalt_text_equal(%s, %s))", l, r);
            else {
                const char *op = "?";
                switch (e->op) {
                    case OP_ADD: op = "+"; break; case OP_SUB: op = "-"; break;
                    case OP_MUL: op = "*"; break; case OP_DIV: op = "/"; break;
                    case OP_MOD: op = "%"; break; case OP_EQ: op = "=="; break;
                    case OP_NE: op = "!="; break; case OP_LT: op = "<"; break;
                    case OP_LE: op = "<="; break; case OP_GT: op = ">"; break;
                    case OP_GE: op = ">="; break; case OP_AND: op = "&&"; break;
                    case OP_OR: op = "||"; break;
                }
                sb_addf(&sb, "(%s %s %s)", l, op, r);
            }
            break;
        }
        case E_LIST_LIT: {
            Type elem = *e->resolved.elemp;
            const char *sfx = list_elem_suffix(elem);
            sb_addf(&sb, "basalt_list_%s_lit(%d, ", sfx, e->nargs);
            if (e->nargs == 0) sb_add(&sb, "NULL");
            else {
                sb_addf(&sb, "(%s[]){", c_type(elem));
                for (int i = 0; i < e->nargs; i++) {
                    char *el = gen_expr(e->args[i], 1);
                    if (i) sb_add(&sb, ", ");
                    sb_add(&sb, el);
                }
                sb_add(&sb, "}");
            }
            sb_add(&sb, ")");
            break;
        }
        case E_STRUCT_LIT: {
            StructDecl *sd = find_struct(e->text);
            sb_addf(&sb, "(BasaltStruct_%s){", c_struct_tag(e->text));
            for (int i = 0; i < e->nargs; i++) {
                Type ft = mk_type(T_ERROR);
                if (sd) for (int j = 0; j < sd->nfields; j++) if (!strcmp(sd->fnames[j], e->fields[i])) ft = sd->ftypes[j];
                char *v = gen_expr(e->args[i], type_owned_kind(ft.kind));
                if (i) sb_add(&sb, ", ");
                sb_addf(&sb, ".bsl_%s = (%s)", e->fields[i], v);
            }
            sb_add(&sb, "}");
            break;
        }
        case E_FIELD: {
            char *l = gen_expr(e->left, 0);
            Type lt = e->left->resolved;
            Type ft = mk_type(T_ERROR);
            if (lt.kind == T_STRUCT) {
                StructDecl *sd = find_struct(lt.sname);
                if (sd) for (int j = 0; j < sd->nfields; j++) if (!strcmp(sd->fnames[j], e->text)) ft = sd->ftypes[j];
            }
            if (ft.kind == T_TEXT) sb_addf(&sb, "basalt_text_dup_of(%s.bsl_%s)", l, e->text);
            else if (ft.kind == T_LIST) sb_addf(&sb, "basalt_list_%s_clone(%s.bsl_%s)", list_elem_suffix(*ft.elemp), l, e->text);
            else if (ft.kind == T_STRUCT) sb_addf(&sb, "basalt_struct_%s_clone(%s.bsl_%s)", c_struct_tag(ft.sname), l, e->text);
            else sb_addf(&sb, "(%s.bsl_%s)", l, e->text);
            break;
        }
        case E_INDEX: {
            const char *sfx = list_elem_suffix(e->resolved);
            char *l = gen_expr(e->left, 0);
            char *idx = gen_expr(e->right, 0);
            sb_addf(&sb, "basalt_list_%s_get(%s, %s)", sfx, l, idx);
            break;
        }
    }
    return sb.buf;
}
/* Emits BasaltList<Elem> types + lit/push/get/set/length/free helpers for
 * every element type. wasm=0: malloc/realloc/free + fprintf bounds trap.
 * wasm=1: arena alloc (grow = fresh buffer + copy), __builtin_trap bounds. */
static void emit_list_runtime(int wasm) {
    static const struct { int kind; const char *ct; } ELEMS[] = {
        {T_WHOLE, "int64_t"}, {T_SMALL, "int32_t"}, {T_BYTE, "uint8_t"},
        {T_FRACTION, "double"}, {T_TRUTH, "bool"}, {T_TEXT, "BasaltText"}
    };
    const char *fail = wasm ? "__builtin_trap();"
                            : "fprintf(stderr, \"runtime error: list index out of bounds\\n\"); exit(1);";
    struct { char ct[48]; char sfx[40]; char cap[48]; int cat; char base[24]; } descs[128];
    int nd = 0;
    for (unsigned ei = 0; ei < sizeof(ELEMS)/sizeof(ELEMS[0]); ei++) {
        snprintf(descs[nd].ct, sizeof descs[nd].ct, "%s", ELEMS[ei].ct);
        snprintf(descs[nd].sfx, sizeof descs[nd].sfx, "%s", list_elem_suffix(mk_type(ELEMS[ei].kind)));
        snprintf(descs[nd].cap, sizeof descs[nd].cap, "%s", list_elem_cap(ELEMS[ei].kind));
        descs[nd].cat = (ELEMS[ei].kind == T_TEXT) ? 1 : 0;
        descs[nd].base[0] = 0;
        nd++;
    }
    for (unsigned ei = 0; ei < sizeof(ELEMS)/sizeof(ELEMS[0]); ei++) {
        snprintf(descs[nd].ct, sizeof descs[nd].ct, "BasaltList%s", list_elem_cap(ELEMS[ei].kind));
        snprintf(descs[nd].sfx, sizeof descs[nd].sfx, "list_%s", list_elem_suffix(mk_type(ELEMS[ei].kind)));
        snprintf(descs[nd].cap, sizeof descs[nd].cap, "List%s", list_elem_cap(ELEMS[ei].kind));
        descs[nd].cat = 2;
        snprintf(descs[nd].base, sizeof descs[nd].base, "%s", list_elem_suffix(mk_type(ELEMS[ei].kind)));
        nd++;
    }
    for (StructDecl *sd = g_structs; sd && nd < 128; sd = sd->next) {
        char *tag = c_struct_tag(sd->name);
        snprintf(descs[nd].ct, sizeof descs[nd].ct, "BasaltStruct_%s", tag);
        snprintf(descs[nd].sfx, sizeof descs[nd].sfx, "%s", tag);
        snprintf(descs[nd].cap, sizeof descs[nd].cap, "%s", tag);
        descs[nd].cat = 3;
        snprintf(descs[nd].base, sizeof descs[nd].base, "%s", tag);
        nd++;
    }
    for (StructDecl *sd = g_ns_structs; sd && nd < 128; sd = sd->next) {
        char *tag = c_struct_tag(sd->name);
        snprintf(descs[nd].ct, sizeof descs[nd].ct, "BasaltStruct_%s", tag);
        snprintf(descs[nd].sfx, sizeof descs[nd].sfx, "%s", tag);
        snprintf(descs[nd].cap, sizeof descs[nd].cap, "%s", tag);
        descs[nd].cat = 3;
        snprintf(descs[nd].base, sizeof descs[nd].base, "%s", tag);
        nd++;
    }
    for (int di = 0; di < nd; di++) {
        const char *ct = descs[di].ct;
        const char *sfx = descs[di].sfx;
        const char *cap = descs[di].cap;
        int cat = descs[di].cat;
        fprintf(g_out, "typedef struct { %s *data; size_t len; size_t cap; } BasaltList%s;\n", ct, cap);
        fprintf(g_out, "BasaltList%s basalt_list_%s_lit(size_t n, const %s *items) { BasaltList%s xs; xs.len = n; xs.cap = n; if (n == 0) { xs.data = NULL; return xs; } ", cap, sfx, ct, cap);
        if (wasm) fprintf(g_out, "xs.data = basalt_wasm_alloc(n * sizeof(%s)); ", ct);
        else fprintf(g_out, "xs.data = malloc(n * sizeof(%s)); if (!xs.data) exit(1); ", ct);
        fprintf(g_out, "memcpy(xs.data, items, n * sizeof(%s)); return xs; }\n", ct);
        fprintf(g_out, "void basalt_list_%s_push(BasaltList%s *xs, %s v) { if (xs->len == xs->cap) { size_t ncap = xs->cap ? xs->cap * 2 : 4; ", sfx, cap, ct);
        if (wasm) fprintf(g_out, "%s *nd = basalt_wasm_alloc(ncap * sizeof(%s)); if (xs->len) memcpy(nd, xs->data, xs->len * sizeof(%s)); xs->data = nd; ", ct, ct, ct);
        else fprintf(g_out, "%s *nd = realloc(xs->data, ncap * sizeof(%s)); if (!nd) exit(1); xs->data = nd; ", ct, ct);
        fprintf(g_out, "xs->cap = ncap; } xs->data[xs->len++] = v; }\n");
        fprintf(g_out, "%s basalt_list_%s_get(BasaltList%s xs, int64_t i) { if (i < 0 || (uint64_t)i >= xs.len) { %s } ", ct, sfx, cap, fail);
        if (cat == 1) fprintf(g_out, "return basalt_text_dup_of(xs.data[i]); }\n");
        else if (cat == 2) fprintf(g_out, "return basalt_list_%s_clone(xs.data[i]); }\n", descs[di].base);
        else if (cat == 3) fprintf(g_out, "return basalt_struct_%s_clone(xs.data[i]); }\n", descs[di].base);
        else fprintf(g_out, "return xs.data[i]; }\n");
        fprintf(g_out, "void basalt_list_%s_set(BasaltList%s *xs, int64_t i, %s v) { if (i < 0 || (uint64_t)i >= xs->len) { %s } ", sfx, cap, ct, fail);
        if (cat == 1) fprintf(g_out, "free(xs->data[i].data); ");
        else if (cat == 2) fprintf(g_out, "basalt_list_%s_free(xs->data[i]); ", descs[di].base);
        else if (cat == 3) fprintf(g_out, "basalt_struct_%s_free(xs->data[i]); ", descs[di].base);
        fprintf(g_out, "xs->data[i] = v; }\n");
        fprintf(g_out, "int64_t basalt_list_%s_length(BasaltList%s xs) { return (int64_t)xs.len; }\n", sfx, cap);
        fprintf(g_out, "BasaltList%s basalt_list_%s_clone(BasaltList%s xs) { BasaltList%s r; r.len = xs.len; r.cap = xs.len; if (xs.len == 0) { r.data = NULL; return r; } ", cap, sfx, cap, cap);
        if (wasm) fprintf(g_out, "r.data = basalt_wasm_alloc(xs.len * sizeof(%s)); ", ct);
        else fprintf(g_out, "r.data = malloc(xs.len * sizeof(%s)); if (!r.data) exit(1); ", ct);
        if (cat == 1) fprintf(g_out, "for (size_t i = 0; i < xs.len; i++) r.data[i] = basalt_text_dup_of(xs.data[i]); ");
        else if (cat == 2) fprintf(g_out, "for (size_t i = 0; i < xs.len; i++) r.data[i] = basalt_list_%s_clone(xs.data[i]); ", descs[di].base);
        else if (cat == 3) fprintf(g_out, "for (size_t i = 0; i < xs.len; i++) r.data[i] = basalt_struct_%s_clone(xs.data[i]); ", descs[di].base);
        else fprintf(g_out, "memcpy(r.data, xs.data, xs.len * sizeof(%s)); ", ct);
        fprintf(g_out, "return r; }\n");
        fprintf(g_out, "void basalt_list_%s_free(BasaltList%s xs) { ", sfx, cap);
        if (cat == 1) fprintf(g_out, "for (size_t i = 0; i < xs.len; i++) free(xs.data[i].data); ");
        else if (cat == 2) fprintf(g_out, "for (size_t i = 0; i < xs.len; i++) basalt_list_%s_free(xs.data[i]); ", descs[di].base);
        else if (cat == 3) fprintf(g_out, "for (size_t i = 0; i < xs.len; i++) basalt_struct_%s_free(xs.data[i]); ", descs[di].base);
        fprintf(g_out, "free(xs.data); }\n");
    }
    fputc('\n', g_out);
}
/* Struct typedefs come before list helpers (lists of structs use
 * BasaltStruct_X); clone/free functions come after list helpers. */
static void emit_struct_typedef_one(StructDecl *sd) {
    char *tag = c_struct_tag(sd->name);
    fprintf(g_out, "typedef struct { ");
    for (int i = 0; i < sd->nfields; i++)
        fprintf(g_out, "%s bsl_%s; ", c_type(sd->ftypes[i]), sd->fnames[i]);
    fprintf(g_out, "} BasaltStruct_%s;\n", tag);
    fprintf(g_out, "BasaltStruct_%s basalt_struct_%s_clone(BasaltStruct_%s v);\n", tag, tag, tag);
    fprintf(g_out, "void basalt_struct_%s_free(BasaltStruct_%s v);\n", tag, tag);
}
static void emit_struct_typedefs(void) {
    for (StructDecl *sd = g_structs; sd; sd = sd->next) emit_struct_typedef_one(sd);
    for (StructDecl *sd = g_ns_structs; sd; sd = sd->next) emit_struct_typedef_one(sd);
}
static void emit_struct_funcs_one(StructDecl *sd) {
    char *tag = c_struct_tag(sd->name);
    fprintf(g_out, "BasaltStruct_%s basalt_struct_%s_clone(BasaltStruct_%s v) { BasaltStruct_%s r; ", tag, tag, tag, tag);
    for (int i = 0; i < sd->nfields; i++) {
        Type ft = sd->ftypes[i];
        if (ft.kind == T_TEXT) fprintf(g_out, "r.bsl_%s = basalt_text_dup_of(v.bsl_%s); ", sd->fnames[i], sd->fnames[i]);
        else if (ft.kind == T_LIST) fprintf(g_out, "r.bsl_%s = basalt_list_%s_clone(v.bsl_%s); ", sd->fnames[i], list_elem_suffix(*ft.elemp), sd->fnames[i]);
        else if (ft.kind == T_STRUCT) fprintf(g_out, "r.bsl_%s = basalt_struct_%s_clone(v.bsl_%s); ", sd->fnames[i], c_struct_tag(ft.sname), sd->fnames[i]);
        else fprintf(g_out, "r.bsl_%s = v.bsl_%s; ", sd->fnames[i], sd->fnames[i]);
    }
    fprintf(g_out, "return r; }\n");
    fprintf(g_out, "void basalt_struct_%s_free(BasaltStruct_%s v) { ", tag, tag);
    for (int i = 0; i < sd->nfields; i++) {
        Type ft = sd->ftypes[i];
        if (ft.kind == T_TEXT) fprintf(g_out, "free(v.bsl_%s.data); ", sd->fnames[i]);
        else if (ft.kind == T_LIST) fprintf(g_out, "basalt_list_%s_free(v.bsl_%s); ", list_elem_suffix(*ft.elemp), sd->fnames[i]);
        else if (ft.kind == T_STRUCT) fprintf(g_out, "basalt_struct_%s_free(v.bsl_%s); ", c_struct_tag(ft.sname), sd->fnames[i]);
    }
    fprintf(g_out, "}\n");
}
static void emit_struct_funcs(void) {
    for (StructDecl *sd = g_structs; sd; sd = sd->next) emit_struct_funcs_one(sd);
    for (StructDecl *sd = g_ns_structs; sd; sd = sd->next) emit_struct_funcs_one(sd);
    fputc('\n', g_out);
}
static void emit_runtime(void) {
    fputs("/* Generated by basaltc (stage-0 bootstrap) from Basalt source. Do not edit by hand. */\n", g_out);
    fputs("#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n#include <stdint.h>\n#include <stdbool.h>\n\n", g_out);
    fputs("typedef struct { char *data; size_t len; } BasaltText;\n", g_out);
    fputs("static BasaltText basalt_text_from_c(const char *s) { size_t n = strlen(s); char *d = malloc(n + 1); if (!d) exit(1); memcpy(d, s, n + 1); BasaltText t; t.data = d; t.len = n; return t; }\n", g_out);
    fputs("static BasaltText basalt_text_concat(BasaltText a, BasaltText b) { BasaltText r; r.len = a.len + b.len; r.data = malloc(r.len + 1); if (!r.data) exit(1); if (a.len) memcpy(r.data, a.data, a.len); if (b.len) memcpy(r.data + a.len, b.data, b.len); r.data[r.len] = 0; free(a.data); free(b.data); return r; }\n", g_out);
    fputs("static bool basalt_text_equal(BasaltText a, BasaltText b) { return a.len == b.len && (a.len == 0 || memcmp(a.data, b.data, a.len) == 0); }\n", g_out);
    fputs("static int64_t basalt_text_length(BasaltText s) { return (int64_t)s.len; }\n", g_out);
    fputs("static BasaltText basalt_whole_to_text(int64_t v) { char buf[32]; int n = snprintf(buf, sizeof buf, \"%lld\", (long long)v); BasaltText t; t.len = (size_t)n; t.data = malloc(t.len + 1); if (!t.data) exit(1); memcpy(t.data, buf, t.len + 1); return t; }\n", g_out);
    fputs("static BasaltText basalt_fraction_to_text(double v) { char buf[64]; int n = snprintf(buf, sizeof buf, \"%.10g\", v); BasaltText t; t.len = (size_t)n; t.data = malloc(t.len + 1); if (!t.data) exit(1); memcpy(t.data, buf, t.len + 1); return t; }\n", g_out);
    fputs("static BasaltText basalt_text_dup_of(BasaltText s) { char *d = malloc(s.len + 1); if (!d) exit(1); if (s.len) memcpy(d, s.data, s.len); d[s.len] = 0; BasaltText t; t.data = d; t.len = s.len; return t; }\n", g_out);
    fputs("static int basalt_argc = 0; static char **basalt_argv = NULL;\n", g_out);
    fputs("static void basalt_set_args(int argc, char **argv) { basalt_argc = argc; basalt_argv = argv; }\n", g_out);
    fputs("static int64_t basalt_arg_count(void) { return (int64_t)basalt_argc; }\n", g_out);
    fputs("static BasaltText basalt_arg_at(int64_t i) { if (i < 0 || i >= basalt_argc) { fprintf(stderr, \"runtime error: command-line argument out of bounds\\n\"); exit(1); } return basalt_text_from_c(basalt_argv[i]); }\n", g_out);
    fputs("static void basalt_exit_with(int64_t n) { exit((int)n); }\n", g_out);
    fputs("static int64_t basalt_text_byte_at(BasaltText s, int64_t i) { if (i < 0 || (uint64_t)i >= s.len) { fprintf(stderr, \"runtime error: text index out of bounds\\n\"); exit(1); } return (int64_t)(unsigned char)s.data[i]; }\n", g_out);
    fputs("static BasaltText basalt_text_of_byte(int64_t v) { if (v < 0 || v > 255) { fprintf(stderr, \"runtime error: text_of_byte argument must be 0..255\\n\"); exit(1); } char *d = malloc(2); if (!d) exit(1); d[0] = (char)v; d[1] = 0; BasaltText t; t.data = d; t.len = 1; return t; }\n", g_out);
    fputs("static BasaltText basalt_text_slice(BasaltText s, int64_t start, int64_t len) { if (start < 0 || len < 0 || start > (int64_t)s.len || len > (int64_t)s.len - start) { fprintf(stderr, \"runtime error: text_slice out of bounds\\n\"); exit(1); } char *d = malloc((size_t)len + 1); if (!d) exit(1); if (len) memcpy(d, s.data + start, (size_t)len); d[len] = 0; BasaltText t; t.data = d; t.len = (size_t)len; return t; }\n", g_out);
    fputs("static BasaltText basalt_read_file(BasaltText path) { FILE *f = fopen(path.data, \"rb\"); if (!f) { fprintf(stderr, \"runtime error: cannot open file '%s'\\n\", path.data); exit(1); } fseek(f, 0, SEEK_END); long n = ftell(f); if (n < 0) n = 0; fseek(f, 0, SEEK_SET); char *d = malloc((size_t)n + 1); if (!d) exit(1); size_t got = fread(d, 1, (size_t)n, f); fclose(f); d[got] = 0; BasaltText t; t.data = d; t.len = got; return t; }\n", g_out);
    fputs("static void basalt_write_file(BasaltText path, BasaltText content) { FILE *f = fopen(path.data, \"wb\"); if (!f) { fprintf(stderr, \"runtime error: cannot open file '%s' for writing\\n\", path.data); exit(1); } if (content.len) fwrite(content.data, 1, content.len, f); fclose(f); }\n", g_out);
    emit_struct_typedefs();
    emit_list_runtime(0);
    emit_struct_funcs();
    fputc('\n', g_out);
}
/* Phase-A wasm32 runtime: no libc. Host (JS/browser) provides printing via
 * module "basalt" imports; allocation is a bump arena and free() is a no-op
 * (memory is reclaimed when the instance is discarded). Text formatting is
 * hand-written so no snprintf/printf is needed. See docs/wasm-gc-plan.md. */
static void emit_runtime_wasm(void) {
    fputs("/* Generated by basaltc --wasm (stage-0 Phase A, plain wasm32 MVP). Do not edit by hand. */\n", g_out);
    fputs("#include <stdint.h>\n#include <stdbool.h>\n#include <stddef.h>\n", g_out);
    fputs("#ifndef INT64_C\n#define INT64_C(c) (c##LL)\n#endif\n\n", g_out);
    fputs("typedef struct { char *data; size_t len; } BasaltText;\n", g_out);
    fputs("__attribute__((import_module(\"basalt\"), import_name(\"print_i32\"))) extern void basalt_print_i32(int32_t);\n", g_out);
    fputs("__attribute__((import_module(\"basalt\"), import_name(\"print_i64\"))) extern void basalt_print_i64(int64_t);\n", g_out);
    fputs("__attribute__((import_module(\"basalt\"), import_name(\"print_f64\"))) extern void basalt_print_f64(double);\n", g_out);
    fputs("__attribute__((import_module(\"basalt\"), import_name(\"print_bool\"))) extern void basalt_print_bool(int32_t);\n", g_out);
    fputs("__attribute__((import_module(\"basalt\"), import_name(\"print_str\"))) extern void basalt_print_str(const char *, int32_t);\n", g_out);
    fputs("static unsigned char basalt_arena[262144];\nstatic size_t basalt_arena_off = 0;\n", g_out);
    fputs("static void *basalt_wasm_alloc(size_t n) { basalt_arena_off = (basalt_arena_off + 7u) & ~(size_t)7u; if (basalt_arena_off + n > sizeof basalt_arena) { for (;;) { } } void *p = basalt_arena + basalt_arena_off; basalt_arena_off += n; return p; }\n", g_out);
    fputs("static void basalt_wasm_free(void *p) { (void)p; }\n#define free basalt_wasm_free\n", g_out);
    fputs("void *memcpy(void *dst, const void *src, size_t n) { unsigned char *d = dst; const unsigned char *s = src; while (n--) *d++ = *s++; return dst; }\n", g_out);
    fputs("void *memset(void *dst, int c, size_t n) { unsigned char *d = dst; while (n--) *d++ = (unsigned char)c; return dst; }\n", g_out);
    fputs("int memcmp(const void *a, const void *b, size_t n) { const unsigned char *x = a; const unsigned char *y = b; while (n--) { if (*x != *y) return (int)*x - (int)*y; x++; y++; } return 0; }\n", g_out);
    fputs("size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }\n", g_out);
    fputs("static BasaltText basalt_text_from_c(const char *s) { size_t n = strlen(s); char *d = basalt_wasm_alloc(n + 1); memcpy(d, s, n + 1); BasaltText t; t.data = d; t.len = n; return t; }\n", g_out);
    fputs("static BasaltText basalt_text_concat(BasaltText a, BasaltText b) { BasaltText r; r.len = a.len + b.len; r.data = basalt_wasm_alloc(r.len + 1); if (a.len) memcpy(r.data, a.data, a.len); if (b.len) memcpy(r.data + a.len, b.data, b.len); r.data[r.len] = 0; free(a.data); free(b.data); return r; }\n", g_out);
    fputs("static bool basalt_text_equal(BasaltText a, BasaltText b) { return a.len == b.len && (a.len == 0 || memcmp(a.data, b.data, a.len) == 0); }\n", g_out);
    fputs("static int64_t basalt_text_length(BasaltText s) { return (int64_t)s.len; }\n", g_out);
    fputs("static BasaltText basalt_whole_to_text(int64_t v) { char tmp[24]; int pos = 24; uint64_t u; if (v < 0) u = (uint64_t)(-(v + 1)) + 1; else u = (uint64_t)v; if (u == 0) tmp[--pos] = '0'; while (u) { tmp[--pos] = (char)('0' + (u % 10)); u /= 10; } if (v < 0) tmp[--pos] = '-'; int n = 24 - pos; BasaltText t; t.len = (size_t)n; t.data = basalt_wasm_alloc(t.len + 1); for (int i = 0; i < n; i++) t.data[i] = tmp[pos + i]; t.data[n] = 0; return t; }\n", g_out);
    fputs("static double basalt_pow10i(int n) { double r = 1.0; while (n > 0) { r *= 10.0; n--; } while (n < 0) { r /= 10.0; n++; } return r; }\n", g_out);
    fputs("static BasaltText basalt_fraction_to_text(double v) { char buf[64]; int bi = 0; const char *special = 0; if (v != v) special = \"nan\"; else if (v > 1.7976931348623157e308) special = \"inf\"; else if (v < -1.7976931348623157e308) special = \"-inf\"; if (special) { while (*special) buf[bi++] = *special++; } else { int neg = 0; if (v < 0) { neg = 1; v = -v; } if (v == 0) { if (neg) buf[bi++] = '-'; buf[bi++] = '0'; } else { int e = 0; double m = v; while (m >= 10.0) { m /= 10.0; e++; } while (m < 1.0) { m *= 10.0; e--; } if (neg) buf[bi++] = '-'; if (e < -4 || e >= 10) { uint64_t sig = (uint64_t)(m * 1e9 + 0.5); if (sig >= 10000000000ULL) { sig /= 10; e++; } char dig[10]; for (int i = 9; i >= 0; i--) { dig[i] = (char)('0' + (sig % 10)); sig /= 10; } buf[bi++] = dig[0]; buf[bi++] = '.'; int last = 10; while (last > 1 && dig[last - 1] == '0') last--; for (int i = 1; i < last; i++) buf[bi++] = dig[i]; if (last == 1) bi--; buf[bi++] = 'e'; if (e < 0) { buf[bi++] = '-'; e = -e; } buf[bi++] = (char)('0' + (e / 10) % 10); buf[bi++] = (char)('0' + e % 10); } else { uint64_t ip = (uint64_t)v; double frac = v - (double)ip; int f = 9 - e; if (f < 0) f = 0; uint64_t scale = 1; for (int i = 0; i < f; i++) scale *= 10ULL; uint64_t fs = (uint64_t)(frac * basalt_pow10i(f) + 0.5); if (fs >= scale) { ip++; fs = 0; } char rev[24]; int ri = 0; if (ip == 0) rev[ri++] = '0'; while (ip) { rev[ri++] = (char)('0' + (ip % 10)); ip /= 10; } while (ri > 0) buf[bi++] = rev[--ri]; if (f > 0) { char fdig[24]; uint64_t t = fs; for (int i = f - 1; i >= 0; i--) { fdig[i] = (char)('0' + (t % 10)); t /= 10; } int last = f; while (last > 0 && fdig[last - 1] == '0') last--; if (last > 0) { buf[bi++] = '.'; for (int i = 0; i < last; i++) buf[bi++] = fdig[i]; } } } } } BasaltText t; t.len = (size_t)bi; t.data = basalt_wasm_alloc(t.len + 1); for (int i = 0; i < bi; i++) t.data[i] = buf[i]; t.data[bi] = 0; return t; }\n", g_out);
    fputs("static void basalt_wasm_print_text(BasaltText t) { basalt_print_str(t.data, (int32_t)t.len); basalt_print_str(\"\\n\", 1); }\n", g_out);
    fputs("static BasaltText basalt_text_dup_of(BasaltText s) { char *d = basalt_wasm_alloc(s.len + 1); if (s.len) memcpy(d, s.data, s.len); d[s.len] = 0; BasaltText t; t.data = d; t.len = s.len; return t; }\n", g_out);
    fputs("static void basalt_set_args(int argc, char **argv) { (void)argc; (void)argv; }\n", g_out);
    fputs("static int64_t basalt_arg_count(void) { return 0; }\n", g_out);
    fputs("static BasaltText basalt_arg_at(int64_t i) { (void)i; __builtin_trap(); }\n", g_out);
    fputs("static void basalt_exit_with(int64_t n) { (void)n; __builtin_trap(); }\n", g_out);
    fputs("static int64_t basalt_text_byte_at(BasaltText s, int64_t i) { if (i < 0 || (uint64_t)i >= s.len) __builtin_trap(); return (int64_t)(unsigned char)s.data[i]; }\n", g_out);
    fputs("static BasaltText basalt_text_of_byte(int64_t v) { if (v < 0 || v > 255) __builtin_trap(); char *d = basalt_wasm_alloc(2); d[0] = (char)v; d[1] = 0; BasaltText t; t.data = d; t.len = 1; return t; }\n", g_out);
    fputs("static BasaltText basalt_text_slice(BasaltText s, int64_t start, int64_t len) { if (start < 0 || len < 0 || start > (int64_t)s.len || len > (int64_t)s.len - start) __builtin_trap(); char *d = basalt_wasm_alloc((size_t)len + 1); if (len) memcpy(d, s.data + start, (size_t)len); d[len] = 0; BasaltText t; t.data = d; t.len = (size_t)len; return t; }\n", g_out);
    fputs("static BasaltText basalt_read_file(BasaltText p) { (void)p; __builtin_trap(); }\n", g_out);
    fputs("static void basalt_write_file(BasaltText p, BasaltText c) { (void)p; (void)c; __builtin_trap(); }\n", g_out);
    emit_struct_typedefs();
    emit_list_runtime(1);
    emit_struct_funcs();
}

static void gen_stmt(Stmt *s);
static void cg_emit_free_sym(CGSym *s);
static void gen_block_contents(Stmt *list) {
    g_cg_depth++;
    CGSym *saved = g_cg;
    for (Stmt *s = list; s; s = s->next) {
        gen_stmt(s);
        if (stmt_returns(s)) break;
    }
    /* free text values declared in this block that were not moved away */
    for (CGSym *s = g_cg; s && s != saved; s = s->next)
        if (type_owned_kind(s->type.kind) && !s->moved) cg_emit_free_sym(s);
    g_cg = saved;
    g_cg_depth--;
}
static int expr_produces_fresh(Expr *e) {
    if (!e) return 0;
    if (e->kind == E_CALL || e->kind == E_TEXT_LIT || e->kind == E_LIST_LIT) return 1;
    if (e->kind == E_BINOP && e->op == OP_ADD) return 1;
    if (e->kind == E_CAST) return expr_produces_fresh(e->left);
    return 0; /* a variable (or cast of one) is borrowed here: never free it */
}
static void cg_emit_free_sym(CGSym *s) {
    char *m = g_cg_mangle(s->name);
    cg_indent(g_ind);
    if (s->type.kind == T_TEXT) {
        fprintf(g_out, "if (%s.data) { free(%s.data); %s.data = NULL; }\n", m, m, m);
    } else if (s->type.kind == T_STRUCT) {
        fprintf(g_out, "basalt_struct_%s_free(%s); %s = (%s){0};\n", c_struct_tag(s->type.sname), m, m, c_type(s->type));
    } else {
        fprintf(g_out, "basalt_list_%s_free(%s); %s.data = NULL; %s.len = 0; %s.cap = 0;\n",
                list_elem_suffix(*s->type.elemp), m, m, m, m);
    }
}
static void gen_stmt(Stmt *s) {
    switch (s->kind) {
        case S_LET: {
            char *m = g_cg_mangle(s->name);
            if (s->expr) {
                char *rhs = gen_expr(s->expr, 1);
                int t = ++g_cg_temp;
                cg_indent(g_ind); fprintf(g_out, "%s _bsl_t%d = (%s);\n", c_type(s->type), t, rhs);
                cg_indent(g_ind); fprintf(g_out, "%s %s = _bsl_t%d;\n", c_type(s->type), m, t);
            } else if (s->type.kind == T_TEXT) {
                cg_indent(g_ind); fprintf(g_out, "BasaltText %s = {NULL, 0};\n", m);
            } else if (s->type.kind == T_STRUCT) {
                cg_indent(g_ind); fprintf(g_out, "%s %s = {0};\n", c_type(s->type), m);
            } else if (s->type.kind == T_LIST) {
                cg_indent(g_ind); fprintf(g_out, "%s %s = {NULL, 0, 0};\n", c_type(s->type), m);
            } else {
                cg_indent(g_ind); fprintf(g_out, "%s %s = 0;\n", c_type(s->type), m);
            }
            cg_declare(s->name, s->type);
            break;
        }
        case S_ASSIGN: {
            CGSym *target = cg_lookup(s->name);
            char *m = g_cg_mangle(s->name);
            int self_assign = (s->expr && s->expr->kind == E_VAR && !strcmp(s->expr->text, s->name));
            if (self_assign) break;
            if (target && type_owned_kind(target->type.kind)) {
                char *rhs = gen_expr(s->expr, 1);
                int t = ++g_cg_temp;
                cg_indent(g_ind); fprintf(g_out, "{ %s _bsl_t%d = (%s);\n", c_type(target->type), t, rhs);
                g_ind++;
                if (!target->moved) cg_emit_free_sym(target);
                cg_indent(g_ind); fprintf(g_out, "%s = _bsl_t%d; }\n", m, t);
                g_ind--;
                target->moved = 0;
            } else {
                char *rhs = gen_expr(s->expr, 1);
                cg_indent(g_ind); fprintf(g_out, "%s = (%s);\n", m, rhs);
                if (target) target->moved = 0;
            }
            break;
        }
        case S_INDEX_ASSIGN: {
            CGSym *target = cg_lookup(s->name);
            Type elem = target ? *target->type.elemp : mk_type(T_ERROR);
            char *idx = gen_expr(s->expr, 0);
            char *val = gen_expr(s->expr2, elem.kind == T_TEXT);
            char *m = g_cg_mangle(s->name);
            cg_indent(g_ind);
            if (elem.kind == T_TEXT) {
                int t = ++g_cg_temp;
                fprintf(g_out, "{ BasaltText _bsl_t%d = (%s); basalt_list_text_set(&(%s), (%s), _bsl_t%d); }\n", t, val, m, idx, t);
            } else {
                fprintf(g_out, "basalt_list_%s_set(&(%s), (%s), (%s));\n", list_elem_suffix(elem), m, idx, val);
            }
            break;
        }
        case S_FIELD_ASSIGN: {
            CGSym *target = cg_lookup(s->name);
            StrBuf lv; sb_init(&lv); sb_addf(&lv, "bsl_%s", s->name);
            Type cur = target ? target->type : mk_type(T_ERROR);
            for (int i = 0; i < s->npath; i++) {
                sb_addf(&lv, ".bsl_%s", s->path[i]);
                StructDecl *sd = (cur.kind == T_STRUCT) ? find_struct(cur.sname) : NULL;
                if (sd) for (int j = 0; j < sd->nfields; j++) if (!strcmp(sd->fnames[j], s->path[i])) cur = sd->ftypes[j];
            }
            char *val = gen_expr(s->expr, type_owned_kind(cur.kind));
            cg_indent(g_ind);
            if (type_owned_kind(cur.kind)) {
                int t = ++g_cg_temp;
                fprintf(g_out, "{ %s _bsl_t%d = (%s);\n", c_type(cur), t, val);
                g_ind++;
                cg_indent(g_ind);
                if (cur.kind == T_TEXT) fprintf(g_out, "if (%s.data) free(%s.data);\n", lv.buf, lv.buf);
                else if (cur.kind == T_LIST) fprintf(g_out, "basalt_list_%s_free(%s);\n", list_elem_suffix(*cur.elemp), lv.buf);
                else fprintf(g_out, "basalt_struct_%s_free(%s);\n", c_struct_tag(cur.sname), lv.buf);
                cg_indent(g_ind); fprintf(g_out, "%s = _bsl_t%d; }\n", lv.buf, t);
                g_ind--;
            } else {
                fprintf(g_out, "%s = (%s);\n", lv.buf, val);
            }
            break;
        }
        case S_IF: {
            char *cond = gen_expr(s->expr, 0);
            cg_indent(g_ind); fprintf(g_out, "if (%s) {\n", cond);
            CGSnap before = cg_snap(); CGSym *head0 = g_cg;
            g_ind++; gen_block_contents(s->body); g_ind--;
            CGSnap then_snap = cg_snap();
            g_cg = head0; cg_snap_restore(&before);
            if (s->else_body) {
                cg_indent(g_ind); fprintf(g_out, "} else {\n");
                g_ind++; gen_block_contents(s->else_body); g_ind--;
                CGSnap else_snap = cg_snap();
                g_cg = head0;
                cg_snap_restore(&before);
                for (int i = 0; i < before.n; i++) {
                    CGSym *sy = before.syms[i]; int tm = 0, em = 0;
                    for (int j = 0; j < then_snap.n; j++) if (then_snap.syms[j] == sy) tm = then_snap.moved[j];
                    for (int j = 0; j < else_snap.n; j++) if (else_snap.syms[j] == sy) em = else_snap.moved[j];
                    sy->moved = tm || em;
                }
                cg_indent(g_ind); fprintf(g_out, "}\n");
            } else if (list_returns(s->body)) {
                cg_snap_restore(&before);
                cg_indent(g_ind); fprintf(g_out, "}\n");
            } else {
                for (int i = 0; i < before.n; i++) {
                    CGSym *sy = before.syms[i]; int tm = before.moved[i];
                    for (int j = 0; j < then_snap.n; j++) if (then_snap.syms[j] == sy) tm = then_snap.moved[j];
                    sy->moved = before.moved[i] || tm;
                }
                cg_indent(g_ind); fprintf(g_out, "}\n");
            }
            break;
        }
        case S_WHILE: {
            char *cond = gen_expr(s->expr, 0);
            cg_indent(g_ind); fprintf(g_out, "while (%s) {\n", cond);
            CGSnap before = cg_snap(); CGSym *head0 = g_cg;
            g_ind++; gen_block_contents(s->body); g_ind--;
            CGSnap after_snap = cg_snap();
            g_cg = head0; cg_snap_restore(&before);
            for (int i = 0; i < before.n; i++) {
                CGSym *sy = before.syms[i]; int am = before.moved[i];
                for (int j = 0; j < after_snap.n; j++) if (after_snap.syms[j] == sy) am = after_snap.moved[j];
                sy->moved = before.moved[i] || am;
            }
            cg_indent(g_ind); fprintf(g_out, "}\n");
            break;
        }
        case S_RETURN: {
            if (!s->expr) {
                /* free live owned text (params + locals in scope), then return */
                CGSym *keep = g_cg;
                for (CGSym *sy = g_cg; sy; sy = sy->next)
                    if (type_owned_kind(sy->type.kind) && !sy->moved) cg_emit_free_sym(sy);
                (void)keep;
                cg_indent(g_ind); fprintf(g_out, "return;\n");
            } else {
                Type rt = g_cur_fn ? g_cur_fn->ret : mk_type(T_NOTHING);
                char *v = gen_expr(s->expr, type_owned_kind(rt.kind));
                int t = ++g_cg_temp;
                cg_indent(g_ind); fprintf(g_out, "%s _bsl_t%d = (%s);\n", c_type(rt), t, v);
                for (CGSym *sy = g_cg; sy; sy = sy->next)
                    if (type_owned_kind(sy->type.kind) && !sy->moved) cg_emit_free_sym(sy);
                cg_indent(g_ind); fprintf(g_out, "return _bsl_t%d;\n", t);
            }
            break;
        }
        case S_PRINT: {
            char *v = gen_expr(s->expr, 0);
            Type pt = s->expr->resolved;
            if (g_wasm) {
                cg_indent(g_ind);
                switch (pt.kind) {
                    case T_TEXT: {
                        int t = ++g_cg_temp;
                        fprintf(g_out, "{ BasaltText _bsl_t%d = (%s); basalt_wasm_print_text(_bsl_t%d);", t, v, t);
                        if (expr_produces_fresh(s->expr)) fprintf(g_out, " free(_bsl_t%d.data);", t);
                        fprintf(g_out, " }\n");
                        break;
                    }
                    case T_SMALL: fprintf(g_out, "basalt_print_i32((int32_t)(%s));\n", v); break;
                    case T_BYTE: fprintf(g_out, "basalt_print_i32((int32_t)(%s));\n", v); break;
                    case T_FRACTION: fprintf(g_out, "basalt_print_f64((double)(%s));\n", v); break;
                    case T_TRUTH: fprintf(g_out, "basalt_print_bool((%s) ? 1 : 0);\n", v); break;
                    default: fprintf(g_out, "basalt_print_i64((int64_t)(%s));\n", v); break;
                }
                break;
            }
            cg_indent(g_ind);
            switch (pt.kind) {
                case T_TEXT: {
                    int t = ++g_cg_temp;
                    if (expr_produces_fresh(s->expr))
                        fprintf(g_out, "{ BasaltText _bsl_t%d = (%s); if (_bsl_t%d.len) fwrite(_bsl_t%d.data, 1, _bsl_t%d.len, stdout); putchar('\\n'); free(_bsl_t%d.data); }\n", t, v, t, t, t, t);
                    else
                        fprintf(g_out, "{ BasaltText _bsl_t%d = (%s); if (_bsl_t%d.len) fwrite(_bsl_t%d.data, 1, _bsl_t%d.len, stdout); putchar('\\n'); }\n", t, v, t, t, t);
                    break;
                }
                case T_SMALL: fprintf(g_out, "printf(\"%%d\\n\", (int)(%s));\n", v); break;
                case T_BYTE: fprintf(g_out, "printf(\"%%u\\n\", (unsigned)(%s));\n", v); break;
                case T_FRACTION: fprintf(g_out, "printf(\"%%.10g\\n\", (double)(%s));\n", v); break;
                case T_TRUTH: fprintf(g_out, "printf(\"%%s\\n\", (%s) ? \"true\" : \"false\");\n", v); break;
                default: fprintf(g_out, "printf(\"%%lld\\n\", (long long)(%s));\n", v); break;
            }
            break;
        }
        case S_BREAK: cg_indent(g_ind); fprintf(g_out, "break;\n"); break;
        case S_CONTINUE: cg_indent(g_ind); fprintf(g_out, "continue;\n"); break;
        case S_EXPR: {
            char *v = gen_expr(s->expr, 0);
            if (s->expr->resolved.kind == T_TEXT && expr_produces_fresh(s->expr)) {
                int t = ++g_cg_temp;
                cg_indent(g_ind); fprintf(g_out, "{ BasaltText _bsl_t%d = (%s); free(_bsl_t%d.data); }\n", t, v, t);
            } else if (s->expr->resolved.kind == T_LIST && expr_produces_fresh(s->expr)) {
                int t = ++g_cg_temp;
                cg_indent(g_ind); fprintf(g_out, "{ %s _bsl_t%d = (%s); basalt_list_%s_free(_bsl_t%d); }\n", c_type(s->expr->resolved), t, v, list_elem_suffix(*s->expr->resolved.elemp), t);
            } else if (s->expr->resolved.kind == T_STRUCT && expr_produces_fresh(s->expr)) {
                int t = ++g_cg_temp;
                cg_indent(g_ind); fprintf(g_out, "{ %s _bsl_t%d = (%s); basalt_struct_%s_free(_bsl_t%d); }\n", c_type(s->expr->resolved), t, v, c_struct_tag(s->expr->resolved.sname), t);
            } else { cg_indent(g_ind); fprintf(g_out, "(%s);\n", v); }
            break;
        }
    }
}
static void gen_function(Func *f) {
    if (f->is_extern) {
        /* Emit extern declaration for FFI */
        const char *ret = f->is_main ? "void" : c_type(f->ret);
        const char *name = f->ns ? xasprintf("bsl_ns_%s_fn_%s", f->ns, f->name)
                             : xasprintf("bsl_fn_%s", f->name);
        fprintf(g_out, "extern %s %s(", ret, name);
        if (!f->nparams) fprintf(g_out, "void");
        for (int i = 0; i < f->nparams; i++)
            fprintf(g_out, "%s%s %s", i ? ", " : "", c_type(f->params[i].type), f->params[i].name);
        fprintf(g_out, ");\n");
        /* Don't generate body - just the declaration */
        return;
    }
    const char *ret = f->is_main ? "void" : c_type(f->ret);
    const char *name = f->is_main ? "bsl_main_fn"
                     : f->ns ? xasprintf("bsl_ns_%s_fn_%s", f->ns, f->name)
                             : xasprintf("bsl_fn_%s", f->name);
    fprintf(g_out, "static %s %s(", ret, name);
    if (f->is_main) fprintf(g_out, "void");
    for (int i = 0; i < f->nparams; i++)
        fprintf(g_out, "%s%s %s", i ? ", " : "", c_type(f->params[i].type), g_cg_mangle(f->params[i].name));
    fprintf(g_out, ") {\n");
    g_cg = NULL; g_cg_depth = 1; g_ind = 1;
    g_cur_fn = f;
    for (int i = 0; i < f->nparams; i++) cg_declare(f->params[i].name, f->params[i].type);
    gen_block_contents(f->body);
    if (!f->is_main && f->ret.kind == T_LIST) fprintf(g_out, "return (%s){NULL, 0, 0};\n", c_type(f->ret));
    else if (!f->is_main && f->ret.kind == T_STRUCT) fprintf(g_out, "return (%s){0};\n", c_type(f->ret));
    else if (!f->is_main && f->ret.kind == T_TEXT) fprintf(g_out, "return (BasaltText){NULL, 0};\n");
    else if (!f->is_main && f->ret.kind != T_NOTHING) fprintf(g_out, "return (%s)0;\n", c_type(f->ret));
    if (f->is_main || f->ret.kind == T_NOTHING) {
        for (CGSym *sy = g_cg; sy; sy = sy->next)
            if (type_owned_kind(sy->type.kind) && !sy->moved) cg_emit_free_sym(sy);
    }
    fprintf(g_out, "}\n\n");
    g_ind = 0;
}
static void emit_program(const char *outpath) {
    g_out = fopen(outpath, "w");
    if (!g_out) { fprintf(stderr, "basaltc: cannot write '%s'\n", outpath); exit(2); }
    if (g_wasm) emit_runtime_wasm(); else emit_runtime();
    for (Const *c = g_consts; c; c = c->next) {
        char *v = gen_expr(c->value, 0);
        fprintf(g_out, "#define BSL_CONST_%s (%s)\n", c->name, v);
    }
    for (Const *c = g_ns_consts; c; c = c->next) {
        char *v = gen_expr(c->value, 0);
        fprintf(g_out, "#define BSL_CONST_%s_%s (%s)\n", c->ns, c->name, v);
    }
    fprintf(g_out, "\n");
    /* prototypes first so functions can call each other in any order */
    for (Func *f = g_funcs; f; f = f->next) {
        if (f->is_main) { fprintf(g_out, "static void bsl_main_fn(void);\n"); continue; }
        if (f->is_extern) continue;  /* extern functions get their prototype from gen_function */
        fprintf(g_out, "static %s bsl_fn_%s(", c_type(f->ret), f->name);
        if (!f->nparams) fprintf(g_out, "void");
        for (int i = 0; i < f->nparams; i++)
            fprintf(g_out, "%s%s %s", i ? ", " : "", c_type(f->params[i].type), g_cg_mangle(f->params[i].name));
        fprintf(g_out, ");\n");
    }
    for (Func *f = g_ns_funcs; f; f = f->next) {
        if (f->is_extern) continue;  /* extern functions get their prototype from gen_function */
        fprintf(g_out, "static %s bsl_ns_%s_fn_%s(", c_type(f->ret), f->ns, f->name);
        if (!f->nparams) fprintf(g_out, "void");
        for (int i = 0; i < f->nparams; i++)
            fprintf(g_out, "%s%s %s", i ? ", " : "", c_type(f->params[i].type), g_cg_mangle(f->params[i].name));
        fprintf(g_out, ");\n");
    }
    fprintf(g_out, "\n");
    for (Func *f = g_funcs; f; f = f->next) gen_function(f);
    for (Func *f = g_ns_funcs; f; f = f->next) gen_function(f);
    fprintf(g_out, "int main(int argc, char **argv) { basalt_set_args(argc, argv); bsl_main_fn(); return 0; }\n");
    fclose(g_out);
}

/* ---------- AST dump (--ast oracle for stage-1b parser parity) ---------- */
static void dump_type_str(Type t, char *buf, size_t n) {
    if (t.kind == T_LIST) {
        char inner[128];
        dump_type_str(*t.elemp, inner, sizeof inner);
        snprintf(buf, n, "list of %.100s", inner);
    }
    else snprintf(buf, n, "%s", type_name(t));
}
static void dump_indent(int ind) { for (int i = 0; i < ind; i++) putchar(' '); }
static void dump_escaped_text(const char *s) {
    putchar('"');
    for (const char *p = s; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '"') fputs("\\\"", stdout);
        else if (c == '\\') fputs("\\\\", stdout);
        else if (c == '\n') fputs("\\n", stdout);
        else if (c == '\t') fputs("\\t", stdout);
        else if (c == '\r') fputs("\\r", stdout);
        else if (c < 32 || c > 126) printf("\\x%02x", c);
        else putchar(c);
    }
    putchar('"');
}
static void dump_expr(Expr *e) {
    if (!e) { printf("0"); return; }
    char tb[64];
    switch (e->kind) {
        case E_WHOLE_LIT: printf("%s", e->tok.text); break;
        case E_FRACTION_LIT: printf("%s", e->tok.text); break;
        case E_TEXT_LIT: dump_escaped_text(e->text); break;
        case E_TRUTH_LIT: printf("%s", e->bval ? "true" : "false"); break;
        case E_VAR: printf("%s", e->text); break;
        case E_CALL:
            printf("%s(", e->text);
            for (int i = 0; i < e->nargs; i++) { if (i) printf(", "); dump_expr(e->args[i]); }
            printf(")");
            break;
        case E_UNOP:
            if (e->op == OP_NOT) printf("(not ");
            else printf("(-");
            dump_expr(e->left);
            printf(")");
            break;
        case E_CAST:
            printf("(");
            dump_expr(e->left);
            dump_type_str(e->cast_type, tb, sizeof tb);
            printf(" as %s)", tb);
            break;
        case E_BINOP:
            printf("(");
            dump_expr(e->left);
            printf(" %s ", e->tok.text);
            dump_expr(e->right);
            printf(")");
            break;
        case E_LIST_LIT:
            printf("[");
            for (int i = 0; i < e->nargs; i++) { if (i) printf(", "); dump_expr(e->args[i]); }
            printf("]");
            break;
        case E_STRUCT_LIT: {
            printf("%s { ", e->text);
            for (int i = 0; i < e->nargs; i++) {
                if (i) printf(", ");
                printf("%s: ", e->fields[i]);
                dump_expr(e->args[i]);
            }
            printf(" }");
            break;
        }
        case E_FIELD:
            dump_expr(e->left);
            printf(".%s", e->text);
            break;
        case E_INDEX:
            dump_expr(e->left);
            printf("[");
            dump_expr(e->right);
            printf("]");
            break;
    }
}
static void dump_stmt(Stmt *s, int ind);
static void dump_block(Stmt *list, int ind) {
    for (Stmt *s = list; s; s = s->next) dump_stmt(s, ind);
}
static void dump_stmt(Stmt *s, int ind) {
    char tb[64];
    dump_indent(ind);
    switch (s->kind) {
        case S_LET:
            printf("LET %s:", s->name);
            dump_type_str(s->type, tb, sizeof tb); printf("%s", tb);
            if (s->expr) { printf(" = "); dump_expr(s->expr); }
            printf(" @%d:%d\n", s->tok.line, s->tok.col);
            break;
        case S_ASSIGN:
            printf("ASSIGN %s = ", s->name); dump_expr(s->expr); printf(" @%d:%d\n", s->tok.line, s->tok.col);
            break;
        case S_INDEX_ASSIGN:
            printf("INDEX_ASSIGN %s[", s->name); dump_expr(s->expr);
            printf("] = "); dump_expr(s->expr2); printf(" @%d:%d\n", s->tok.line, s->tok.col);
            break;
        case S_IF:
            printf("IF "); dump_expr(s->expr); printf(" @%d:%d\n", s->tok.line, s->tok.col);
            dump_block(s->body, ind + 2);
            if (s->else_body) {
                dump_indent(ind); printf(s->else_is_if ? "ELSEIF\n" : "ELSE\n");
                dump_block(s->else_body, ind + 2);
            }
            break;
        case S_WHILE:
            printf("WHILE "); dump_expr(s->expr); printf(" @%d:%d\n", s->tok.line, s->tok.col);
            dump_block(s->body, ind + 2);
            break;
        case S_RETURN:
            printf("RETURN");
            if (s->expr) { printf(" "); dump_expr(s->expr); }
            printf(" @%d:%d\n", s->tok.line, s->tok.col);
            break;
        case S_PRINT:
            printf("PRINT "); dump_expr(s->expr); printf(" @%d:%d\n", s->tok.line, s->tok.col);
            break;
        case S_BREAK: printf("BREAK @%d:%d\n", s->tok.line, s->tok.col); break;
        case S_CONTINUE: printf("CONTINUE @%d:%d\n", s->tok.line, s->tok.col); break;
        case S_FIELD_ASSIGN:
            printf("FIELD_ASSIGN %s", s->name);
            for (int i = 0; i < s->npath; i++) printf(".%s", s->path[i]);
            printf(" = "); dump_expr(s->expr); printf(" @%d:%d\n", s->tok.line, s->tok.col);
            break;
        case S_EXPR:
            printf("EXPR "); dump_expr(s->expr); printf(" @%d:%d\n", s->tok.line, s->tok.col);
            break;
    }
}
static void dump_struct_decl(StructDecl *sd) {
    char tb[64];
    printf("STRUCT %s ", sd->name);
    for (int i = 0; i < sd->nfields; i++) {
        if (i) printf(",");
        dump_type_str(sd->ftypes[i], tb, sizeof tb);
        printf("%s:%s", sd->fnames[i], tb);
    }
    printf(" @%d:%d\n", sd->tok.line, sd->tok.col);
}
static void dump_const_decl(Const *c) {
    char tb[64];
    printf("CONST %s ", c->name);
    dump_type_str(c->type, tb, sizeof tb); printf("%s ", tb);
    dump_expr(c->value);
    printf(" @%d:%d\n", c->tok.line, c->tok.col);
}
static void dump_func_decl(Func *f) {
    char tb[64];
    if (f->is_main) {
        printf("MAIN @%d:%d\n", f->tok.line, f->tok.col);
    } else {
        printf("FUNC %s (", f->name);
        for (int i = 0; i < f->nparams; i++) {
            if (i) printf(", ");
            dump_type_str(f->params[i].type, tb, sizeof tb);
            printf("%s:%s", f->params[i].name, tb);
        }
        dump_type_str(f->ret, tb, sizeof tb);
        printf(") -> %s @%d:%d\n", tb, f->tok.line, f->tok.col);
    }
}
static void dump_program_ast(void) {
    printf("PROGRAM\n");
    for (StructDecl *sd = g_structs; sd; sd = sd->next) dump_struct_decl(sd);
    for (StructDecl *sd = g_ns_structs; sd; sd = sd->next) dump_struct_decl(sd);
    for (Const *c = g_consts; c; c = c->next) dump_const_decl(c);
    for (Const *c = g_ns_consts; c; c = c->next) dump_const_decl(c);
    for (Func *f = g_funcs; f; f = f->next) { dump_func_decl(f); dump_block(f->body, 0); }
    for (Func *f = g_ns_funcs; f; f = f->next) { dump_func_decl(f); dump_block(f->body, 0); }
}

static void usage(const char *argv0) {
    fprintf(stderr,
        "basaltc - stage-0 Basalt bootstrap compiler (.basalt -> C11)\n"
        "usage: %s <file.basalt> -o <output.c>\n"
        "       %s <file.basalt>            (writes <name>.c next to the source)\n"
        "       %s --wasm <file.basalt> -o <output.c>  (no-libc C for clang wasm32)\n"
        "       %s --tokens <file.basalt>     (print tokens as kind|line|col|lexeme)\n"
        "       %s --ast <file.basalt>        (print parsed AST dump, parity oracle)\n"
        "then build the C with any C11 compiler, e.g.: cc -O2 -std=c11 out.c -o prog\n",
        argv0, argv0, argv0, argv0, argv0);
}
int main(int argc, char **argv) {
    const char *input = NULL, *output = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-o") && i + 1 < argc) output = argv[++i];
        else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) { usage(argv[0]); return 0; }
        else if (!strcmp(argv[i], "--wasm")) g_wasm = 1;
        else if (!strcmp(argv[i], "--tokens")) g_dump_tokens = 1;
        else if (!strcmp(argv[i], "--ast")) g_dump_ast = 1;
        else if (!strcmp(argv[i], "--check")) g_check_only = 1;
        else if (!input) input = argv[i];
        else { fprintf(stderr, "basaltc: unexpected argument '%s'\n", argv[i]); usage(argv[0]); return 2; }
    }
    if (!input) { usage(argv[0]); return 2; }
    if (!output) {
        /* derive <input>.c from the input path */
        size_t n = strlen(input);
        char *derive = xmalloc(n + 3);
        memcpy(derive, input, n); strcpy(derive + n, ".c");
        output = derive;
    }
    g_input_path = (char*)input;
    if (g_dump_tokens) {
        TokenList tl = lex_file(input, input, 1, 1);
        for (int i = 0; i < tl.n; i++)
            printf("%d|%d|%d|%s\n", tl.toks[i].kind, tl.toks[i].line, tl.toks[i].col, tl.toks[i].text);
        return g_errors ? 1 : 0;
    }
    parse_program_file(input, input, 1, 1, NULL);
    if (g_dump_ast) {
        if (g_errors) return 1;
        dump_program_ast();
        return 0;
    }
    if (g_check_only) {
        if (!g_errors) check_program();
        if (g_errors) { printf("ERROR %d\n", g_first_err_line); return 1; }
        printf("OK\n");
        return 0;
    }
    if (!g_errors) check_program();
    if (g_errors) {
        fprintf(stderr, "basaltc: %d error(s); no output written\n", g_errors);
        return 1;
    }
    emit_program(output);
    return 0;
}

