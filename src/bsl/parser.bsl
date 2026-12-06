// parser.bsl - stage 1b slice 2: the Basalt parser, written in Basalt.
//
// Imports the lexer library (src/bsl/lexer.bsl) and compiles by the
// stage-0/1a C bootstrap. Reads a .bsl file, tokenizes it, parses it
// with recursive descent (same grammar/precedence as the C parser in
// src/basaltc.c), and prints an AST dump identical in format to the
// C compiler's `--ast` oracle. `make test` diffs the two outputs.
//
// Parser state convention (no structs/globals/multi-return in Basalt):
//   state is a list of text:  st[0] = position (whole as text)
//                             st[1] = result slot (dump text)
//                             st[2+i] = token i (kind|line|col|lexeme)
// Every parse function takes the state list (moved in), advances
// st[0], leaves its result in st[1], and returns the state list.
// Peek helpers never take the state (that would move it); callers
// extract a token copy via st[p+2] indexing and inspect that.
//
// Dump format (indentation = 2 spaces per block level):
//   PROGRAM / CONST name type expr / FUNC name (p:t, ...) -> ret / MAIN
//   LET x:type [= expr] · ASSIGN x = e · INDEX_ASSIGN x[i] = e
//   IF e <block> [ELSE <block>] · WHILE e <block> · RETURN [e]
//   PRINT e · BREAK · CONTINUE · EXPR e
//   expressions inline: literals raw, (a + b), (not a), (-a),
//   (a as type), f(a, b), [a, b], xs[i], grouped exprs transparent.
//
// Imports are expanded before parsing (expand_imports below): legacy
// `import "f.bsl"` splices the file's tokens in (merge model), and
// stage-2.2 `import "f.bsl" as Ns` parks the file's tokens in a region
// after the main EOF (markers "%%NSBEGIN:<ns>|<line>" / "%%NSEND") which
// parse_program parses separately: namespaced struct types get their
// canonical "Ns.Name" spelling, qualified refs `Ns.member` keep their
// source text, and the dump stays byte-identical to the C compiler's
// --ast. A "%%NSM|..." member table (after a "%%NSTABLE" marker) carries
// the namespace names to the checker/codegen drivers. Diagnostics print
// to stdout (no stderr builtin yet) with exit status 1 on any error, so
// the harness checks exit codes for invalid inputs, not message text.

import "lexer.bsl"

make function parse_int(s: text) -> whole {
    let v: whole = 0
    let i: whole = 0
    while i < text_length(s) {
        let b: whole = byte_at(s, i)
        if b == 124 {
            break
        }
        if b >= 48 and b <= 57 {
            v = v * 10 + (b - 48)
        }
        i = i + 1
    }
    return v
}

// Field n (0-based) of a token encoding. Field 3 is the remainder of
// the string (it may itself contain '|'), fields 0..2 end at '|'.
make function field(t: text, n: whole) -> text {
    let cur: whole = 0
    let start: whole = 0
    let i: whole = 0
    while i < text_length(t) {
        if byte_at(t, i) == 124 and cur < 3 {
            if cur == n {
                return text_slice(t, start, i - start)
            }
            cur = cur + 1
            start = i + 1
        }
        i = i + 1
    }
    if cur == n {
        return text_slice(t, start, text_length(t) - start)
    }
    return ""
}

make function tok_kind(t: text) -> whole {
    return parse_int(field(t, 0))
}

make function tok_line(t: text) -> whole {
    return parse_int(field(t, 1))
}

make function tok_col(t: text) -> whole {
    return parse_int(field(t, 2))
}

make function tok_text(t: text) -> text {
    return field(t, 3)
}

make function indent_str(n: whole) -> text {
    let s: text = ""
    let i: whole = 0
    while i < n {
        s = s + " "
        i = i + 1
    }
    return s
}

make function hex2(b: whole) -> text {
    let digs: text = "0123456789abcdef"
    return text_slice(digs, b / 16, 1) + text_slice(digs, b % 16, 1)
}

make function escape_text(s: text) -> text {
    let out: text = "\""
    let i: whole = 0
    while i < text_length(s) {
        let b: whole = byte_at(s, i)
        if b == 34 {
            out = out + "\\\""
        } else if b == 92 {
            out = out + "\\\\"
        } else if b == 10 {
            out = out + "\\n"
        } else if b == 9 {
            out = out + "\\t"
        } else if b == 13 {
            out = out + "\\r"
        } else if b < 32 or b > 126 {
            out = out + "\\x" + hex2(b)
        } else {
            out = out + text_of_byte(b)
        }
        i = i + 1
    }
    return out + "\""
}

make function adv(st: list of text) -> list of text {
    let p: whole = parse_int(st[0])
    st[0] = whole_to_text(p + 1)
    return st
}

make function expect_kind(st: list of text, kind: whole, what: text) -> list of text {
    let p: whole = parse_int(st[0])
    if tok_kind(st[p + 2]) != kind {
        print "error: expected " + what + " at " + whole_to_text(tok_line(st[p + 2])) + ":" + whole_to_text(tok_col(st[p + 2]))
        exit_with(1)
    }
    st[0] = whole_to_text(p + 1)
    return st
}

make function dir_of(path: text) -> text {
    let slash: whole = -1
    let i: whole = text_length(path) - 1
    while i >= 0 {
        if byte_at(path, i) == 47 {
            slash = i
            break
        }
        i = i - 1
    }
    if slash < 0 {
        return ""
    }
    return text_slice(path, 0, slash + 1)
}

// Membership test for the seen-set of already-expanded import paths
// (unit-separator-separated). The imported EOF token is dropped by
// expand_imports; the outer EOF remains.
make function seen_contains(seen: text, path: text) -> truth {
    let start: whole = 0
    let i: whole = 0
    while i <= text_length(seen) {
        if i == text_length(seen) or byte_at(seen, i) == 31 {
            if i > start and text_slice(seen, start, i - start) == path {
                return true
            }
            start = i + 1
        }
        i = i + 1
    }
    return false
}

// Stage-2.2 namespaced imports (`import "f.bsl" as Ns`): the imported
// file's tokens are NOT spliced into the main stream. Instead they are
// appended after the main EOF, wrapped in marker entries, and
// parse_program parses them as a separate namespace region (dumping the
// declarations with canonical `Ns.Name` struct types, exactly like the C
// compiler's --ast dump). A table of namespace members ("%%NSM|..." lines)
// is appended after a "%%NSTABLE" marker for the checker/codegen drivers.
//
//   import "path.bsl"        — legacy merge: spliced as in stage 0.
//   import "path.bsl" as Ns  — namespaced region; duplicate namespace
//                              names and namespaced imports nested inside
//                              a namespaced import are compile errors.
// `nsd` counts how many namespaced imports we are inside (0 = top-level
// file); `depth` guards runaway nesting; `seen` (unit-separator-separated
// file paths) detects import cycles.
make function expand_imports(toks: list of text, dir: text, seen: text, nsd: whole, depth: whole) -> list of text {
    if depth > 16 {
        print "error: import cycle or nesting too deep"
        exit_with(1)
    }
    let out: list of text = []
    let regions: list of text = []
    let aliases: list of text = []
    let i: whole = 0
    while i < list_length(toks) {
        let tok: text = toks[i]
        let tk: whole = tok_kind(text_slice(tok, 0, text_length(tok)))
        if tk == 17 and i + 1 < list_length(toks) {
            let ipath: text = tok_text(toks[i + 1])
            let ialias: text = ""
            let advn: whole = 2
            if i + 2 < list_length(toks) and tok_kind(toks[i + 2]) == 21 {
                if i + 3 < list_length(toks) and tok_kind(toks[i + 3]) == 1 {
                    ialias = tok_text(toks[i + 3])
                    advn = 4
                } else {
                    print "error: expected a module alias name after 'as'"
                    exit_with(1)
                }
            }
            if ialias != "" {
                let dup: truth = false
                let ai: whole = 0
                while ai < list_length(aliases) {
                    if aliases[ai] == ialias {
                        dup = true
                    }
                    ai = ai + 1
                }
                if dup {
                    print "ERROR " + whole_to_text(tok_line(toks[i + 1]))
                    exit_with(1)
                }
                if nsd > 0 {
                    print "ERROR " + whole_to_text(tok_line(toks[i + 3]))
                    exit_with(1)
                }
                list_push(aliases, text_slice(ialias, 0, text_length(ialias)))
            }
            let full: text = text_slice(dir, 0, text_length(dir)) + ipath
            if seen_contains(text_slice(seen, 0, text_length(seen)), text_slice(full, 0, text_length(full))) {
                print "error: import cycle detected"
                exit_with(1)
            }
            let newseen: text = text_slice(seen, 0, text_length(seen)) + text_slice(full, 0, text_length(full)) + text_of_byte(31)
            let subtoks: list of text = tokenize(read_file(full))
            let subnsd: whole = nsd
            if ialias != "" {
                subnsd = nsd + 1
            }
            let expanded: list of text = expand_imports(subtoks, dir_of(full), text_slice(newseen, 0, text_length(newseen)), subnsd, depth + 1)
            if ialias != "" {
                // Namespaced: park the region (it is appended after the main
                // EOF below). The trailing EOF of the sub-file is dropped.
                // The alias token's line rides along for diagnostics.
                list_push(regions, "%%NSBEGIN:" + text_slice(ialias, 0, text_length(ialias)) + "|" + whole_to_text(tok_line(toks[i + 3])))
                let j: whole = 0
                while j < list_length(expanded) - 1 {
                    list_push(regions, expanded[j])
                    j = j + 1
                }
                list_push(regions, "%%NSEND")
            } else {
                let j2: whole = 0
                while j2 < list_length(expanded) - 1 {
                    list_push(out, expanded[j2])
                    j2 = j2 + 1
                }
            }
            i = i + advn
        } else {
            list_push(out, tok)
            i = i + 1
        }
    }
    let k: whole = 0
    while k < list_length(regions) {
        list_push(out, regions[k])
        k = k + 1
    }
    return out
}

// First index of bytev in s at or after `start`, or -1 (parser-local copy
// of the checker's find_byte_from).
make function find_byte(s: text, start: whole, bytev: whole) -> whole {
    let i: whole = start
    while i < text_length(s) {
        if byte_at(s, i) == bytev {
            return i
        }
        i = i + 1
    }
    return -1
}

make function pfx(s: text, prefix: text) -> truth {
    if text_length(prefix) > text_length(s) {
        return false
    }
    let i: whole = 0
    while i < text_length(prefix) {
        if byte_at(s, i) != byte_at(prefix, i) {
            return false
        }
        i = i + 1
    }
    return true
}

// Is `name` a namespace imported by this program? Registered by
// parse_program's pre-scan as "%%NSALIAS:<name>" entries after the EOF.
make function is_known_ns(st: list of text, name: text) -> list of text {
    let want: text = "%%NSALIAS:" + text_slice(name, 0, text_length(name))
    let i: whole = 2
    while i < list_length(st) {
        if st[i] == want {
            st[1] = "1"
            return st
        }
        i = i + 1
    }
    st[1] = "0"
    return st
}

// The namespace currently being parsed ("" = the top-level file). Kept in
// the "%%NSCUR:<ns>" tail entry, updated by parse_program.
make function cur_ns_of(st: list of text) -> list of text {
    let i: whole = 2
    while i < list_length(st) {
        if pfx(st[i], "%%NSCUR:") {
            st[1] = text_slice(st[i], 8, text_length(st[i]) - 8)
            return st
        }
        i = i + 1
    }
    st[1] = ""
    return st
}

make function is_struct_name(st: list of text, name: text) -> list of text {
    let i: whole = 2
    let eof: whole = -1
    while i < list_length(st) {
        if tok_kind(st[i]) == 0 {
            eof = i
            break
        }
        i = i + 1
    }
    if eof < 0 {
        st[1] = "0"
        return st
    }
    let j: whole = eof + 1
    while j < list_length(st) {
        if st[j] == name {
            st[1] = "1"
            return st
        }
        j = j + 1
    }
    st[1] = "0"
    return st
}

make function parse_type(st: list of text) -> list of text {
    let p: whole = parse_int(st[0])
    if tok_kind(st[p + 2]) == 24 {
        st = adv(st)
        st = expect_kind(st, 25, "'of' after 'list'")
        st = parse_type(st)
        let inner: text = st[1]
        st[1] = "list of " + inner
        return st
    }
    let word: text = tok_text(st[p + 2])
    let ok: truth = false
    if word == "whole" or word == "small" or word == "byte" or word == "fraction" or word == "truth" or word == "text" or word == "nothing" {
        ok = true
    }
    if not ok {
        st = is_struct_name(st, text_slice(word, 0, text_length(word)))
        if st[1] == "1" {
            ok = true
        }
    }
    if not ok {
        // stage 2.2: qualified type `Ns.Member` against a namespaced import
        let pc: whole = parse_int(st[0])
        if tok_kind(st[pc + 3]) == 49 and pc + 3 < list_length(st) - 2 and tok_kind(st[pc + 4]) == 1 {
            st = is_known_ns(st, text_slice(word, 0, text_length(word)))
            if st[1] == "1" {
                let qname: text = text_slice(word, 0, text_length(word)) + "." + tok_text(text_slice(st[pc + 4], 0, text_length(st[pc + 4])))
                st = is_struct_name(st, text_slice(qname, 0, text_length(qname)))
                if st[1] == "1" {
                    st = adv(st)
                    st = adv(st)
                    st = adv(st)
                    st[1] = qname
                    return st
                }
                print "error: namespace '" + text_slice(word, 0, text_length(word)) + "' has no struct '" + tok_text(st[pc + 4]) + "' at " + whole_to_text(tok_line(st[pc + 2])) + ":" + whole_to_text(tok_col(st[pc + 2]))
                exit_with(1)
            }
        }
        // inside a namespaced import, the file's own structs are used bare
        st = cur_ns_of(st)
        let cns: text = st[1]
        if cns != "" {
            let canon: text = cns + "." + text_slice(word, 0, text_length(word))
            st = is_struct_name(st, text_slice(canon, 0, text_length(canon)))
            if st[1] == "1" {
                st = adv(st)
                st[1] = canon
                return st
            }
        }
    }
    if not ok {
        print "error: expected a type name at " + whole_to_text(tok_line(st[p + 2])) + ":" + whole_to_text(tok_col(st[p + 2]))
        exit_with(1)
    }
    st = adv(st)
    st[1] = word
    return st
}

make function parse_primary(st: list of text) -> list of text {
    let p: whole = parse_int(st[0])
    let ck: whole = tok_kind(st[p + 2])
    let res: text = ""

    if ck == 2 or ck == 3 {
        res = tok_text(st[p + 2])
        st = adv(st)
    } else if ck == 4 {
        res = escape_text(tok_text(st[p + 2]))
        st = adv(st)
    } else if ck == 22 or ck == 23 {
        res = tok_text(st[p + 2])
        st = adv(st)
    } else if ck == 26 {
        st = adv(st)
        st = parse_expr(st)
        res = st[1]
        st = expect_kind(st, 27, "')'")
    } else if ck == 30 {
        st = adv(st)
        res = "["
        let p2: whole = parse_int(st[0])
        let first: truth = true
        while tok_kind(st[p2 + 2]) != 31 {
            st = parse_expr(st)
            let el: text = st[1]
            if not first {
                res = res + ", "
            }
            first = false
            res = res + el
            let pc: whole = parse_int(st[0])
            if tok_kind(st[pc + 2]) == 32 {
                st = adv(st)
            } else {
                break
            }
            p2 = parse_int(st[0])
        }
        st = expect_kind(st, 31, "']' after list elements")
        res = res + "]"
    } else if ck == 1 {
        res = tok_text(st[p + 2])
        st = adv(st)
        // stage 2.2: qualified `Ns.member` (call, struct literal, or value)
        // — the dump keeps the qualified source text, exactly like the C
        // compiler. Post-dot idents (field access) never take this path.
        let pcq: whole = parse_int(st[0])
        if tok_kind(st[pcq + 2]) == 49 and pcq + 2 < list_length(st) - 2 and tok_kind(st[pcq + 3]) == 1 {
            st = is_known_ns(st, text_slice(res, 0, text_length(res)))
            if st[1] == "1" {
                res = res + "." + tok_text(st[pcq + 3])
                st = adv(st)
                st = adv(st)
            }
        }
        let pc: whole = parse_int(st[0])
        let isstruct: truth = false
        if tok_kind(st[pc + 2]) == 28 {
            st = is_struct_name(st, text_slice(res, 0, text_length(res)))
            if st[1] == "1" {
                isstruct = true
            }
            if not isstruct {
                // inside a namespaced import, bare struct literals are
                // dumped with their canonical ns.Name
                st = cur_ns_of(st)
                let cns2: text = st[1]
                if cns2 != "" {
                    let canon2: text = cns2 + "." + text_slice(res, 0, text_length(res))
                    st = is_struct_name(st, text_slice(canon2, 0, text_length(canon2)))
                    if st[1] == "1" {
                        res = canon2
                        isstruct = true
                    }
                }
            }
        }
        if isstruct {
            st = adv(st)
            res = res + " { "
            let first2: truth = true
            let pfl: whole = parse_int(st[0])
            while tok_kind(st[pfl + 2]) != 29 {
                let pfn: whole = parse_int(st[0])
                let fname2: text = tok_text(st[pfn + 2])
                st = adv(st)
                st = expect_kind(st, 33, "':' after the struct field name")
                st = parse_expr(st)
                let fval: text = st[1]
                if not first2 {
                    res = res + ", "
                }
                first2 = false
                res = res + fname2 + ": " + fval
                let pcm: whole = parse_int(st[0])
                if tok_kind(st[pcm + 2]) == 32 {
                    st = adv(st)
                } else {
                    break
                }
                pfl = parse_int(st[0])
            }
            st = expect_kind(st, 29, "'}' after struct literal fields")
            res = res + " }"
        } else if tok_kind(st[pc + 2]) == 26 {
            st = adv(st)
            res = res + "("
            let first: truth = true
            let pa: whole = parse_int(st[0])
            while tok_kind(st[pa + 2]) != 27 {
                st = parse_expr(st)
                let arg: text = st[1]
                if not first {
                    res = res + ", "
                }
                first = false
                res = res + arg
                let pb: whole = parse_int(st[0])
                if tok_kind(st[pb + 2]) == 32 {
                    st = adv(st)
                } else {
                    break
                }
                pa = parse_int(st[0])
            }
            st = expect_kind(st, 27, "')' after call arguments")
            res = res + ")"
        }
    } else {
        print "error: expected an expression at " + whole_to_text(tok_line(st[p + 2])) + ":" + whole_to_text(tok_col(st[p + 2]))
        exit_with(1)
    }

    // postfix: indexing and casts, interleaved like the C parser
    while true {
        let pp: whole = parse_int(st[0])
        let pk: whole = tok_kind(st[pp + 2])
        if pk == 30 {
            st = adv(st)
            st = parse_expr(st)
            let idx: text = st[1]
            st = expect_kind(st, 31, "']' after the index")
            res = res + "[" + idx + "]"
        } else if pk == 49 {
            st = adv(st)
            let pf3: whole = parse_int(st[0])
            let fname3: text = tok_text(st[pf3 + 2])
            st = adv(st)
            res = res + "." + fname3
        } else if pk == 21 {
            st = adv(st)
            st = parse_type(st)
            let ty: text = st[1]
            res = "(" + res + " as " + ty + ")"
        } else {
            break
        }
    }

    st[1] = res
    return st
}

make function parse_unary(st: list of text) -> list of text {
    let p: whole = parse_int(st[0])
    let ck: whole = tok_kind(st[p + 2])
    if ck == 20 {
        st = adv(st)
        st = parse_unary(st)
        let inner: text = st[1]
        st[1] = "(not " + inner + ")"
        return st
    }
    if ck == 43 {
        st = adv(st)
        st = parse_unary(st)
        let inner2: text = st[1]
        st[1] = "(-" + inner2 + ")"
        return st
    }
    return parse_primary(st)
}

make function parse_mul(st: list of text) -> list of text {
    st = parse_unary(st)
    let left: text = st[1]
    while true {
        let p: whole = parse_int(st[0])
        let k: whole = tok_kind(st[p + 2])
        if k == 44 or k == 45 or k == 46 {
            let op: text = tok_text(st[p + 2])
            st = adv(st)
            st = parse_unary(st)
            let right: text = st[1]
            left = "(" + left + " " + op + " " + right + ")"
        } else {
            break
        }
    }
    st[1] = left
    return st
}

make function parse_add(st: list of text) -> list of text {
    st = parse_mul(st)
    let left: text = st[1]
    while true {
        let p: whole = parse_int(st[0])
        let k: whole = tok_kind(st[p + 2])
        if k == 42 or k == 43 {
            let op: text = tok_text(st[p + 2])
            st = adv(st)
            st = parse_mul(st)
            let right: text = st[1]
            left = "(" + left + " " + op + " " + right + ")"
        } else {
            break
        }
    }
    st[1] = left
    return st
}

make function parse_cmp(st: list of text) -> list of text {
    st = parse_add(st)
    let left: text = st[1]
    while true {
        let p: whole = parse_int(st[0])
        let k: whole = tok_kind(st[p + 2])
        if k == 36 or k == 37 or k == 38 or k == 39 or k == 40 or k == 41 {
            let op: text = tok_text(st[p + 2])
            st = adv(st)
            st = parse_add(st)
            let right: text = st[1]
            left = "(" + left + " " + op + " " + right + ")"
        } else {
            break
        }
    }
    st[1] = left
    return st
}

make function parse_and(st: list of text) -> list of text {
    st = parse_cmp(st)
    let left: text = st[1]
    while true {
        let p: whole = parse_int(st[0])
        let k: whole = tok_kind(st[p + 2])
        if k == 18 {
            let op: text = tok_text(st[p + 2])
            st = adv(st)
            st = parse_cmp(st)
            let right: text = st[1]
            left = "(" + left + " " + op + " " + right + ")"
        } else {
            break
        }
    }
    st[1] = left
    return st
}

make function parse_or(st: list of text) -> list of text {
    st = parse_and(st)
    let left: text = st[1]
    while true {
        let p: whole = parse_int(st[0])
        let k: whole = tok_kind(st[p + 2])
        if k == 19 {
            let op: text = tok_text(st[p + 2])
            st = adv(st)
            st = parse_and(st)
            let right: text = st[1]
            left = "(" + left + " " + op + " " + right + ")"
        } else {
            break
        }
    }
    st[1] = left
    return st
}

make function parse_expr(st: list of text) -> list of text {
    return parse_or(st)
}

make function parse_stmt(st: list of text, ind: whole) -> list of text {
    let p: whole = parse_int(st[0])
    let ck: whole = tok_kind(st[p + 2])
    let indt: text = indent_str(ind)
    let eline: whole = tok_line(st[p + 2])
    let ecol: whole = tok_col(st[p + 2])
    let result: text = ""

    if ck == 9 {
        st = adv(st)
        let pn: whole = parse_int(st[0])
        let name: text = tok_text(st[pn + 2])
        st = adv(st)
        st = expect_kind(st, 33, "':' and a type after the variable name")
        st = parse_type(st)
        let ty: text = st[1]
        result = indt + "LET " + name + ":" + ty
        let pa: whole = parse_int(st[0])
        if tok_kind(st[pa + 2]) == 35 {
            st = adv(st)
            st = parse_expr(st)
            let init: text = st[1]
            result = result + " = " + init
        }
        st[1] = result
    } else if ck == 10 {
        st = adv(st)
        st = parse_expr(st)
        let cond: text = st[1]
        st = parse_block(st, ind + 2)
        let body: text = st[1]
        result = indt + "IF " + cond
        if body != "" {
            result = result + "\n" + body
        }
        let pe: whole = parse_int(st[0])
        if tok_kind(st[pe + 2]) == 11 {
            st = adv(st)
            let pf: whole = parse_int(st[0])
            if tok_kind(st[pf + 2]) == 10 {
                result = result + "\n" + indent_str(ind) + "ELSEIF"
                st = parse_stmt(st, ind + 2)
                let elseif: text = st[1]
                result = result + "\n" + elseif
            } else {
                result = result + "\n" + indent_str(ind) + "ELSE"
                st = parse_block(st, ind + 2)
                let eblock: text = st[1]
                if eblock != "" {
                    result = result + "\n" + eblock
                }
            }
        }
        st[1] = result
    } else if ck == 12 {
        st = adv(st)
        st = parse_expr(st)
        let cond2: text = st[1]
        st = parse_block(st, ind + 2)
        let wbody: text = st[1]
        result = indt + "WHILE " + cond2
        if wbody != "" {
            result = result + "\n" + wbody
        }
        st[1] = result
    } else if ck == 13 {
        st = adv(st)
        result = indt + "RETURN"
        let pr: whole = parse_int(st[0])
        let rk: whole = tok_kind(st[pr + 2])
        if rk != 29 and rk != 0 {
            st = parse_expr(st)
            let rv: text = st[1]
            result = result + " " + rv
        }
        st[1] = result
    } else if ck == 14 {
        st = adv(st)
        st = parse_expr(st)
        let pv: text = st[1]
        st[1] = indt + "PRINT " + pv
    } else if ck == 15 {
        st = adv(st)
        st[1] = indt + "BREAK"
    } else if ck == 16 {
        st = adv(st)
        st[1] = indt + "CONTINUE"
    } else if ck == 1 {
        let name2: text = tok_text(st[p + 2])
        let k2: whole = 0
        if p + 1 < list_length(st) - 2 {
            k2 = tok_kind(st[p + 3])
        }
        if k2 == 35 {
            st = adv(st)
            st = adv(st)
            st = parse_expr(st)
            let av: text = st[1]
            st[1] = indt + "ASSIGN " + name2 + " = " + av
        } else if k2 == 30 {
            let savep: whole = p
            st = adv(st)
            st = adv(st)
            st = parse_expr(st)
            let idx: text = st[1]
            st = expect_kind(st, 31, "']' after the index")
            let pi: whole = parse_int(st[0])
            if tok_kind(st[pi + 2]) == 35 {
                st = adv(st)
                st = parse_expr(st)
                let iv: text = st[1]
                st[1] = indt + "INDEX_ASSIGN " + name2 + "[" + idx + "] = " + iv
            } else {
                st[0] = whole_to_text(savep)
                st = parse_expr(st)
                let ev: text = st[1]
                st[1] = indt + "EXPR " + ev
            }
        } else if k2 == 49 {
            let savep2: whole = p
            st = adv(st)
            let path: text = name2
            while true {
                let pd2: whole = parse_int(st[0])
                if tok_kind(st[pd2 + 2]) != 49 {
                    break
                }
                st = adv(st)
                let pf4: whole = parse_int(st[0])
                let fname4: text = tok_text(st[pf4 + 2])
                st = adv(st)
                path = path + "." + fname4
            }
            let pa2: whole = parse_int(st[0])
            if tok_kind(st[pa2 + 2]) == 35 {
                st = adv(st)
                st = parse_expr(st)
                let fv: text = st[1]
                st[1] = indt + "FIELD_ASSIGN " + path + " = " + fv
            } else {
                st[0] = whole_to_text(savep2)
                st = parse_expr(st)
                let ev3: text = st[1]
                st[1] = indt + "EXPR " + ev3
            }
        } else {
            st = parse_expr(st)
            let ev2: text = st[1]
            st[1] = indt + "EXPR " + ev2
        }
    } else {
        print "error: expected a statement at " + whole_to_text(tok_line(st[p + 2])) + ":" + whole_to_text(tok_col(st[p + 2]))
        exit_with(1)
    }

    let ps: whole = parse_int(st[0])
    if tok_kind(st[ps + 2]) == 34 {
        st = adv(st)
    }
    let fin: text = st[1]
    let nl: whole = text_length(fin)
    let fi: whole = 0
    while fi < text_length(fin) {
        if byte_at(fin, fi) == 10 {
            nl = fi
            break
        }
        fi = fi + 1
    }
    st[1] = text_slice(fin, 0, nl) + " @" + whole_to_text(eline) + ":" + whole_to_text(ecol) + text_slice(fin, nl, text_length(fin) - nl)
    return st
}

make function parse_block(st: list of text, ind: whole) -> list of text {
    st = expect_kind(st, 28, "'{' to start a block")
    let acc: text = ""
    while true {
        let p: whole = parse_int(st[0])
        let k: whole = tok_kind(st[p + 2])
        if k == 29 or k == 0 {
            break
        }
        st = parse_stmt(st, ind)
        let sd: text = st[1]
        if acc != "" {
            acc = acc + "\n" + sd
        } else {
            acc = sd
        }
    }
    st = expect_kind(st, 29, "'}' to close a block")
    st[1] = acc
    return st
}

// Parses `struct Name { fields }` from the cursor. Dumps the STRUCT line
// (name prefixed with `prefix`, i.e. the canonical "Ns.Name" for
// namespaced regions) into st[1] and registers the (prefixed) name in the
// struct-name registry after the EOF token.
make function parse_struct_decl(st: list of text, prefix: text) -> list of text {
    st = adv(st)
    st = adv(st)
    let psn: whole = parse_int(st[0])
    let sname: text = tok_text(st[psn + 2])
    let sline: whole = tok_line(st[psn + 2])
    let scol: whole = tok_col(st[psn + 2])
    st = adv(st)
    st = expect_kind(st, 28, "'{' to start the struct fields")
    let fields: text = ""
    let firstf: truth = true
    while true {
        let pf2: whole = parse_int(st[0])
        let fk: whole = tok_kind(st[pf2 + 2])
        if fk == 29 or fk == 0 {
            break
        }
        let fname: text = tok_text(st[pf2 + 2])
        st = adv(st)
        st = expect_kind(st, 33, "':' and a type for the struct field")
        st = parse_type(st)
        let fty: text = st[1]
        if not firstf {
            fields = fields + ","
        }
        firstf = false
        fields = fields + fname + ":" + fty
        let pc2: whole = parse_int(st[0])
        if tok_kind(st[pc2 + 2]) == 32 {
            st = adv(st)
        }
    }
    st = expect_kind(st, 29, "'}' to close the struct fields")
    let canon: text = text_slice(prefix, 0, text_length(prefix)) + text_slice(sname, 0, text_length(sname))
    st[1] = "\nSTRUCT " + text_slice(canon, 0, text_length(canon)) + " " + fields + " @" + whole_to_text(sline) + ":" + whole_to_text(scol)
    list_push(st, canon)
    return st
}

// Parses `constant Name: ty = literal`; dumps the CONST line into st[1].
make function parse_const_decl(st: list of text, prefix: text) -> list of text {
    st = adv(st)
    st = adv(st)
    let pn: whole = parse_int(st[0])
    let cname: text = tok_text(st[pn + 2])
    let cline: whole = tok_line(st[pn + 2])
    let ccol: whole = tok_col(st[pn + 2])
    st = adv(st)
    st = expect_kind(st, 33, "':' and a type for the constant")
    st = parse_type(st)
    let cty: text = st[1]
    st = expect_kind(st, 35, "'=' and a literal value for the constant")
    st = parse_expr(st)
    let cval: text = st[1]
    st[1] = "\nCONST " + prefix + cname + " " + cty + " " + cval + " @" + whole_to_text(cline) + ":" + whole_to_text(ccol)
    return st
}

// Parses `function Name(params) -> ret { body }`; dumps the FUNC line and
// body into st[1].
make function parse_func_decl(st: list of text, prefix: text) -> list of text {
    st = adv(st)
    st = adv(st)
    let pf: whole = parse_int(st[0])
    let fname: text = tok_text(st[pf + 2])
    let fline: whole = tok_line(st[pf + 2])
    let fcol: whole = tok_col(st[pf + 2])
    st = adv(st)
    st = expect_kind(st, 26, "'(' before the parameter list")
    let params: text = ""
    let first: truth = true
    let pp2: whole = parse_int(st[0])
    while tok_kind(st[pp2 + 2]) != 27 {
        let pnm: whole = parse_int(st[0])
        let pname: text = tok_text(st[pnm + 2])
        st = adv(st)
        st = expect_kind(st, 33, "':' and a type for the parameter")
        st = parse_type(st)
        let pty: text = st[1]
        if not first {
            params = params + ", "
        }
        first = false
        params = params + pname + ":" + pty
        let pcm: whole = parse_int(st[0])
        if tok_kind(st[pcm + 2]) == 32 {
            st = adv(st)
        } else {
            break
        }
        pp2 = parse_int(st[0])
    }
    st = expect_kind(st, 27, "')' after the parameter list")
    st = expect_kind(st, 47, "'->' and a return type")
    st = parse_type(st)
    let ret: text = st[1]
    st = parse_block(st, 0)
    let fbody: text = st[1]
    let line: text = "\nFUNC " + prefix + fname + " (" + params + ") -> " + ret + " @" + whole_to_text(fline) + ":" + whole_to_text(fcol)
    if fbody != "" {
        line = line + "\n" + fbody
    }
    st[1] = line
    return st
}

// Skips a `main function { ... }` body inside a namespaced import (the C
// parser rejects it; the body is still consumed so parsing stays in sync
// and the checker reports the missing entry point).
make function skip_main_decl(st: list of text) -> list of text {
    st = adv(st)
    st = adv(st)
    st = expect_kind(st, 6, "'function' after 'make main'")
    st = parse_block(st, 0)
    st[1] = ""
    return st
}

make function parse_program(st: list of text) -> list of text {
    let out: text = "PROGRAM"
    let sout: text = ""
    let cout: text = ""
    let fout: text = ""
    // Pre-scan the namespace regions parked after the main EOF: register
    // each alias ("%%NSALIAS:") and the region's own struct names under
    // their canonical "Ns.Name", so qualified refs and struct literals in
    // the main file resolve while it is parsed.
    let eofi: whole = -1
    let si: whole = 2
    while si < list_length(st) {
        if tok_kind(st[si]) == 0 {
            eofi = si
            break
        }
        si = si + 1
    }
    list_push(st, "%%NSCUR:")
    let nsc: whole = list_length(st) - 1
    if eofi >= 0 {
        let ri: whole = eofi + 1
        while ri < list_length(st) {
            if pfx(st[ri], "%%NSBEGIN:") {
                // marker format: "%%NSBEGIN:<ns>|<alias-line>" (the line is
                // always present — expand_imports writes it unconditionally)
                let spec: text = text_slice(st[ri], 10, text_length(st[ri]) - 10)
                let bar: whole = find_byte(text_slice(spec, 0, text_length(spec)), 0, 124)
                let rns: text = text_slice(spec, 0, bar)
                list_push(st, "%%NSALIAS:" + text_slice(rns, 0, text_length(rns)))
                let rj: whole = ri + 1
                while rj < list_length(st) and st[rj] != "%%NSEND" {
                    if tok_kind(st[rj]) == 5 and rj + 2 < list_length(st) {
                        if tok_kind(st[rj + 1]) == 48 and tok_kind(st[rj + 2]) == 1 {
                            list_push(st, text_slice(rns, 0, text_length(rns)) + "." + tok_text(st[rj + 2]))
                        }
                    }
                    rj = rj + 1
                }
                ri = rj
            } else {
                ri = ri + 1
            }
        }
    }
    while true {
        let p: whole = parse_int(st[0])
        let k: whole = tok_kind(st[p + 2])
        if k == 0 {
            break
        }
        if k == 17 {
            print "error: import is not supported by the Basalt parser slice yet"
            exit_with(1)
        }
        if k != 5 {
            print "error: expected 'make' at top level at " + whole_to_text(tok_line(st[p + 2])) + ":" + whole_to_text(tok_col(st[p + 2]))
            exit_with(1)
        }
        let pw: whole = parse_int(st[0]) + 1
        let wk: whole = tok_kind(st[pw + 2])
        if wk == 48 {
            st = parse_struct_decl(st, "")
            sout = sout + st[1]
        } else if wk == 8 {
            st = parse_const_decl(st, "")
            cout = cout + st[1]
        } else if wk == 7 {
            let mline: whole = tok_line(st[pw + 2])
            let mcol: whole = tok_col(st[pw + 2])
            st = adv(st)
            st = adv(st)
            st = expect_kind(st, 6, "'function' after 'make main'")
            st = parse_block(st, 0)
            let mbody: text = st[1]
            fout = fout + "\nMAIN @" + whole_to_text(mline) + ":" + whole_to_text(mcol)
            if mbody != "" {
                fout = fout + "\n" + mbody
            }
        } else if wk == 6 {
            st = parse_func_decl(st, "")
            fout = fout + st[1]
        } else {
            print "error: expected 'constant', 'function', or 'main' after 'make'"
            exit_with(1)
        }
    }
    // Namespace regions (stage 2.2): dump their structs into the STRUCT
    // group, consts into the CONST group, and functions after all of the
    // main file's functions — the exact --ast layout of the C compiler.
    // A "%%NSM|..." member table is built for the checker/codegen drivers.
    let nsm: list of text = []
    if eofi >= 0 {
        let ri2: whole = eofi + 1
        while ri2 < list_length(st) {
            if pfx(st[ri2], "%%NSBEGIN:") {
                // marker format: "%%NSBEGIN:<ns>|<alias-line>"
                let spec2: text = text_slice(st[ri2], 10, text_length(st[ri2]) - 10)
                let bar2: whole = find_byte(text_slice(spec2, 0, text_length(spec2)), 0, 124)
                let rns2: text = text_slice(spec2, 0, bar2)
                let aline: whole = parse_int(text_slice(spec2, bar2 + 1, text_length(spec2) - (bar2 + 1)))
                st[nsc] = "%%NSCUR:" + text_slice(rns2, 0, text_length(rns2))
                list_push(nsm, "NSM|" + text_slice(rns2, 0, text_length(rns2)) + "|ns|" + whole_to_text(aline))
                let rstart: whole = ri2 + 1
                let rend: whole = rstart
                let rj2: whole = rstart
                while rj2 < list_length(st) and st[rj2] != "%%NSEND" {
                    rj2 = rj2 + 1
                }
                rend = rj2
                st[0] = whole_to_text(rstart - 2)
                while parse_int(st[0]) + 2 < rend {
                    let tk5: whole = tok_kind(st[parse_int(st[0]) + 2])
                    if tk5 != 5 {
                        print "error: expected 'make' at top level at " + whole_to_text(tok_line(st[parse_int(st[0]) + 2])) + ":" + whole_to_text(tok_col(st[parse_int(st[0]) + 2]))
                        exit_with(1)
                    }
                    let wk5: whole = tok_kind(st[parse_int(st[0]) + 3])
                    if wk5 == 48 {
                        st = parse_struct_decl(st, text_slice(rns2, 0, text_length(rns2)) + ".")
                        sout = sout + st[1]
                    } else if wk5 == 8 {
                        let rcn: whole = parse_int(st[0])
                        let cnametok: text = tok_text(st[rcn + 4])
                        st = parse_const_decl(st, "")
                        cout = cout + st[1]
                        list_push(nsm, "NSM|" + text_slice(rns2, 0, text_length(rns2)) + "|const|" + cnametok)
                    } else if wk5 == 6 {
                        let rfn: whole = parse_int(st[0])
                        let fnametok: text = tok_text(st[rfn + 4])
                        st = parse_func_decl(st, "")
                        fout = fout + st[1]
                        list_push(nsm, "NSM|" + text_slice(rns2, 0, text_length(rns2)) + "|func|" + fnametok)
                    } else if wk5 == 7 {
                        st = skip_main_decl(st)
                    } else {
                        print "error: expected 'constant', 'function', or 'main' after 'make'"
                        exit_with(1)
                    }
                }
                st[nsc] = "%%NSCUR:"
                ri2 = rend + 1
            } else {
                ri2 = ri2 + 1
            }
        }
    }
    // Namespace member table for the checker/codegen drivers (read from
    // state positions at and beyond the dump-line count).
    list_push(st, "%%NSTABLE")
    let ti: whole = 0
    while ti < list_length(nsm) {
        list_push(st, nsm[ti])
        ti = ti + 1
    }
    st[1] = out + sout + cout + fout
    return st
}

// NOTE: no main function here by design — this file is the parser
// library imported by parser_main.bsl (tool driver) and checker.bsl
// (stage 1b slice 3). A program gets exactly one main.
