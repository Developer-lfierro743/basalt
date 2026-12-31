#ifndef BASALT_RUNTIME_H
#define BASALT_RUNTIME_H

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

static inline void bsl_print(const char* s) {
    puts(s ? s : "");
}

static inline const char* bsl_read_file(const char* path) {
    if (!path) return "";

    FILE* f = fopen(path, "rb");
    if (!f) return "";

    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return "";
    }

    long len = ftell(f);
    if (len < 0) {
        fclose(f);
        return "";
    }
    rewind(f);

    char* buf = (char*)malloc((size_t)len + 1);
    if (!buf) {
        fclose(f);
        return "";
    }

    size_t read_bytes = fread(buf, 1, (size_t)len, f);
    fclose(f);
    buf[read_bytes] = '\0';
    return buf;
}

static inline long long bsl_str_len(const char* s) {
    long long n = 0;
    if (!s) return 0;
    while (s[n] != '\0') {
        n++;
    }
    return n;
}

static inline long long bsl_char_at(const char* s, long long idx) {
    if (!s || idx < 0) return 0;
    return (unsigned char)s[idx];
}

static inline void bsl_print_long_long(long long n) {
    printf("%lld", n);
}

/* List runtime */
typedef struct {
    void** data;
    long long len;
    long long cap;
} BslList;

static inline BslList* bsl_list_new(long long initial_cap) {
    if (initial_cap < 8) initial_cap = 8;
    BslList* l = (BslList*)malloc(sizeof(BslList));
    if (!l) return NULL;
    l->data = (void**)malloc((size_t)initial_cap * sizeof(void*));
    if (!l->data) { free(l); return NULL; }
    l->len = 0;
    l->cap = initial_cap;
    return l;
}

static inline void bsl_list_free(BslList* l) {
    if (l) {
        free(l->data);
        free(l);
    }
}

static inline long long bsl_list_len(BslList* l) {
    return l ? l->len : 0;
}

static inline void* bsl_list_get(BslList* l, long long idx) {
    if (!l || idx < 0 || idx >= l->len) return NULL;
    return l->data[idx];
}

static inline bool bsl_list_push(BslList* l, void* item) {
    if (!l) return false;
    if (l->len >= l->cap) {
        long long new_cap = l->cap * 2;
        void** new_data = (void**)realloc(l->data, (size_t)new_cap * sizeof(void*));
        if (!new_data) return false;
        l->data = new_data;
        l->cap = new_cap;
    }
    l->data[l->len++] = item;
    return true;
}

static inline void bsl_print_list(BslList* l) {
    if (!l) { bsl_print("[]"); return; }
    bsl_print("[");
    for (long long i = 0; i < l->len; i++) {
        if (i > 0) bsl_print(", ");
        /* For now, just print pointer address - proper formatting needs type info */
        printf("%p", l->data[i]);
    }
    bsl_print("]");
}

#ifndef BSL_TOKEN_BUF_MAX
#define BSL_TOKEN_BUF_MAX 65536

typedef struct {
    long long kind;
    long long start;
    long long len;
    long long line;
} BslTokenEntry;

static BslTokenEntry bsl_token_buf[BSL_TOKEN_BUF_MAX];
static long long bsl_token_count_buf = 0;
static long long bsl_token_cursor = 0;

static inline void bsl_tok_reset(void) {
    bsl_token_count_buf = 0;
    bsl_token_cursor = 0;
}

static inline long long bsl_tok_push(long long kind, long long start, long long len, long long line) {
    if (bsl_token_count_buf >= BSL_TOKEN_BUF_MAX) {
        return 0;
    }
    long long idx = bsl_token_count_buf;
    bsl_token_buf[idx].kind = kind;
    bsl_token_buf[idx].start = start;
    bsl_token_buf[idx].len = len;
    bsl_token_buf[idx].line = line;
    bsl_token_count_buf += 1;
    return 1;
}

static inline long long bsl_tok_total(void) {
    return bsl_token_count_buf;
}

static inline long long bsl_tok_peek_kind(long long offset) {
    long long idx = bsl_token_cursor + offset;
    if (idx < 0 || idx >= bsl_token_count_buf) {
        return 0;
    }
    return bsl_token_buf[idx].kind;
}

static inline long long bsl_tok_peek_len(long long offset) {
    long long idx = bsl_token_cursor + offset;
    if (idx < 0 || idx >= bsl_token_count_buf) {
        return 0;
    }
    return bsl_token_buf[idx].len;
}

static inline long long bsl_tok_peek_line(long long offset) {
    long long idx = bsl_token_cursor + offset;
    if (idx < 0 || idx >= bsl_token_count_buf) {
        return 0;
    }
    return bsl_token_buf[idx].line;
}

static inline long long bsl_tok_advance(void) {
    if (bsl_token_cursor >= bsl_token_count_buf) {
        return 0;
    }
    long long kind = bsl_token_buf[bsl_token_cursor].kind;
    bsl_token_cursor += 1;
    return kind;
}
#endif

#endif

