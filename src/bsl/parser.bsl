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
// Slice limitations (honest): `import` is rejected (no module merging
// in this slice — parity sources avoid imports); diagnostics print to
// stdout (no stderr builtin yet) with exit status 1 on any error, so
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

// Splices imported files' tokens in place of each `import "path"` pair,
// recursively. depth guards import cycles (limit 16, slice limitation:
// the C compiler detects exact cycles; deep chains >16 are rejected
// here). The imported EOF token is dropped; the outer EOF remains.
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

make function expand_imports(toks: list of text, dir: text, seen: text, depth: whole) -> list of text {
    if depth > 16 {
        print "error: import cycle or nesting too deep"
        exit_with(1)
    }
    let out: list of text = []
    let i: whole = 0
    while i < list_length(toks) {
        let tok: text = toks[i]
        if tok_kind(text_slice(tok, 0, text_length(tok))) == 17 and i + 1 < list_length(toks) {
            let ipath: text = tok_text(toks[i + 1])
            let full: text = text_slice(dir, 0, text_length(dir)) + ipath
            if seen_contains(text_slice(seen, 0, text_length(seen)), text_slice(full, 0, text_length(full))) {
                print "error: import cycle detected"
                exit_with(1)
            }
            let newseen: text = text_slice(seen, 0, text_length(seen)) + text_slice(full, 0, text_length(full)) + text_of_byte(31)
            let subsrc: text = read_file(full)
            let subdir: text = dir_of(full)
            let subtoks: list of text = tokenize(subsrc)
            let expanded: list of text = expand_imports(subtoks, subdir, text_slice(newseen, 0, text_length(newseen)), depth + 1)
            let j: whole = 0
            while j < list_length(expanded) - 1 {
                list_push(out, expanded[j])
                j = j + 1
            }
            i = i + 2
        } else {
            list_push(out, tok)
            i = i + 1
        }
    }
    return out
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
        let pc: whole = parse_int(st[0])
        let isstruct: truth = false
        if tok_kind(st[pc + 2]) == 28 {
            st = is_struct_name(st, text_slice(res, 0, text_length(res)))
            if st[1] == "1" {
                isstruct = true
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

make function parse_program(st: list of text) -> list of text {
    let out: text = "PROGRAM"
    let sout: text = ""
    let cout: text = ""
    let fout: text = ""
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
        st = adv(st)
        let pw: whole = parse_int(st[0])
        let wk: whole = tok_kind(st[pw + 2])
        if wk == 48 {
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
            sout = sout + "\nSTRUCT " + text_slice(sname, 0, text_length(sname)) + " " + fields + " @" + whole_to_text(sline) + ":" + whole_to_text(scol)
            list_push(st, sname)
        } else if wk == 8 {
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
            cout = cout + "\nCONST " + cname + " " + cty + " " + cval + " @" + whole_to_text(cline) + ":" + whole_to_text(ccol)
        } else if wk == 7 {
            let mline: whole = tok_line(st[pw + 2])
            let mcol: whole = tok_col(st[pw + 2])
            st = adv(st)
            st = expect_kind(st, 6, "'function' after 'make main'")
            st = parse_block(st, 0)
            let mbody: text = st[1]
            fout = fout + "\nMAIN @" + whole_to_text(mline) + ":" + whole_to_text(mcol)
            if mbody != "" {
                fout = fout + "\n" + mbody
            }
        } else if wk == 6 {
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
            fout = fout + "\nFUNC " + fname + " (" + params + ") -> " + ret + " @" + whole_to_text(fline) + ":" + whole_to_text(fcol)
            if fbody != "" {
                fout = fout + "\n" + fbody
            }
        } else {
            print "error: expected 'constant', 'function', or 'main' after 'make'"
            exit_with(1)
        }
    }
    st[1] = out + sout + cout + fout
    return st
}

// NOTE: no main function here by design — this file is the parser
// library imported by parser_main.bsl (tool driver) and checker.bsl
// (stage 1b slice 3). A program gets exactly one main.
