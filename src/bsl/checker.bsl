// checker.bsl - stage 1b slice 3: the Basalt checker, written in Basalt.
//
// Imports the parser library (which imports the lexer library), parses
// the input file to the AST dump, then checks the dump with rules and
// diagnostics mirroring the C checker in src/basaltc.c. Verdict parity
// with the C `--check` oracle (stdout "OK" or "ERROR <line>", exit
// status) is diffed by `make test` over all good/bad/example sources.
//
// Checker state is one list of text with a 16-slot header:
//   [0] line cursor (index into the lines section)
//   [1] result slot (type for expr_check / returns flag for stmts)
//   [2] current function return type
//   [3] loop depth
//   [4] scope depth
//   [5] symbol count        [6] function count
//   [7] expr cursor         [8] expr expected type
//   [9] expr text           [10] literal info   [11] root variable
//   [12] current source line (for ERROR verdicts)
//   [13] line count         [14] snapshot text
//   [15] current namespace ("" outside namespaced-import bodies)
// Sections after the header: symbols (name|type|init|moved|depth|const),
// functions (name|ret|paramsCSV), then dump lines. Beyond the dump lines
// rides the namespace member table ("NSM|..." records, appended by the
// drivers from the parser's %%NSTABLE tail). All state helpers take the
// state list and return it (move in, move out), results via slot [1] —
// the same convention as the parser slice.

import "parser.bsl"

make function field_n(t: text, n: whole) -> text {
    let cur: whole = 0
    let start: whole = 0
    let i: whole = 0
    while i < text_length(t) {
        if byte_at(t, i) == 124 {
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

make function parse_signed(s: text) -> whole {
    let v: whole = 0
    let neg: truth = false
    let i: whole = 0
    while i < text_length(s) {
        let b: whole = byte_at(s, i)
        if b == 45 {
            neg = true
        } else if b >= 48 and b <= 57 {
            v = v * 10 + (b - 48)
        }
        i = i + 1
    }
    if neg {
        return 0 - v
    }
    return v
}

make function starts_with(s: text, prefix: text) -> truth {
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

make function is_list_type(t: text) -> truth {
    return starts_with(text_slice(t, 0, text_length(t)), "list of ")
}

make function elem_type(t: text) -> text {
    return text_slice(t, 8, text_length(t) - 8)
}

make function is_num_type(t: text) -> truth {
    return t == "whole" or t == "small" or t == "byte" or t == "fraction"
}

make function is_owned_type(t: text) -> truth {
    return t == "text" or is_list_type(text_slice(t, 0, text_length(t))) or (t != "whole" and t != "small" and t != "byte" and t != "fraction" and t != "truth" and t != "nothing" and t != "")
}

make function type_depth(t: text) -> whole {
    let d: whole = 0
    let u: text = text_slice(t, 0, text_length(t))
    while is_list_type(text_slice(u, 0, text_length(u))) {
        d = d + 1
        u = elem_type(text_slice(u, 0, text_length(u)))
    }
    return d
}

make function type_valid(t: text) -> truth {
    if type_depth(text_slice(t, 0, text_length(t))) > 2 {
        return false
    }
    let u: text = text_slice(t, 0, text_length(t))
    while is_list_type(text_slice(u, 0, text_length(u))) {
        u = elem_type(text_slice(u, 0, text_length(u)))
    }
    return u == "whole" or u == "small" or u == "byte" or u == "fraction" or u == "truth" or u == "text"
}

make function is_struct_type(st: list of text, t: text) -> list of text {
    let u: text = text_slice(t, 0, text_length(t))
    while is_list_type(text_slice(u, 0, text_length(u))) {
        u = elem_type(text_slice(u, 0, text_length(u)))
    }
    st = sym_find(st, "struct:" + text_slice(u, 0, text_length(u)))
    if parse_signed(st[1]) >= 0 {
        st[1] = "1"
    } else {
        st[1] = "0"
    }
    return st
}

make function type_known(st: list of text, t: text) -> list of text {
    if type_depth(text_slice(t, 0, text_length(t))) > 2 {
        st[1] = "0"
        return st
    }
    let u: text = text_slice(t, 0, text_length(t))
    while is_list_type(text_slice(u, 0, text_length(u))) {
        u = elem_type(text_slice(u, 0, text_length(u)))
    }
    if u == "whole" or u == "small" or u == "byte" or u == "fraction" or u == "truth" or u == "text" {
        st[1] = "1"
        return st
    }
    st = is_struct_type(st, text_slice(t, 0, text_length(t)))
    return st
}

make function struct_field_type(st: list of text, sname: text, fname: text) -> list of text {
    st = sym_find(st, "struct:" + text_slice(sname, 0, text_length(sname)))
    let sidx: whole = parse_signed(st[1])
    if sidx < 0 {
        st[1] = ""
        return st
    }
    st = sym_field(st, sidx, 1)
    let csv: text = st[1]
    let pp: whole = 0
    while pp < text_length(csv) {
        let seg_end: whole = find_byte_from(text_slice(csv, 0, text_length(csv)), pp, 44)
        if seg_end < 0 {
            seg_end = text_length(csv)
        }
        let seg: text = text_slice(csv, pp, seg_end - pp)
        let colon9: whole = find_byte_from(text_slice(seg, 0, text_length(seg)), 0, 58)
        if text_slice(seg, 0, colon9) == fname {
            st[1] = text_slice(seg, colon9 + 1, text_length(seg) - (colon9 + 1))
            return st
        }
        pp = seg_end + 1
    }
    st[1] = ""
    return st
}

make function scan_word(s: text, pos: whole) -> text {
    let i: whole = pos
    while i < text_length(s) {
        let b: whole = byte_at(s, i)
        if (b >= 97 and b <= 122) or (b >= 65 and b <= 90) or (b >= 48 and b <= 57) or b == 95 {
            i = i + 1
        } else {
            break
        }
    }
    return text_slice(s, pos, i - pos) + "|" + whole_to_text(i)
}

// Like scan_word, but a '.' continues the word when followed by an ident
// start — canonical namespaced struct types ("Ns.Name") scan as one word.
make function scan_type_word(s: text, pos: whole) -> text {
    let i: whole = pos
    while i < text_length(s) {
        let b: whole = byte_at(s, i)
        if (b >= 97 and b <= 122) or (b >= 65 and b <= 90) or (b >= 48 and b <= 57) or b == 95 {
            i = i + 1
        } else if b == 46 and i + 1 < text_length(s) {
            let nb: whole = byte_at(s, i + 1)
            if (nb >= 97 and nb <= 122) or (nb >= 65 and nb <= 90) or nb == 95 {
                i = i + 1
            } else {
                break
            }
        } else {
            break
        }
    }
    return text_slice(s, pos, i - pos) + "|" + whole_to_text(i)
}

make function scan_type(s: text, pos: whole) -> text {
    if pos + 8 <= text_length(s) and text_slice(s, pos, 8) == "list of " {
        let inner: text = scan_type(text_slice(s, 0, text_length(s)), pos + 8)
        return "list of " + field(text_slice(inner, 0, text_length(inner)), 0) + "|" + field(text_slice(inner, 0, text_length(inner)), 1)
    }
    return scan_type_word(text_slice(s, 0, text_length(s)), pos)
}

make function find_byte_from(s: text, start: whole, bytev: whole) -> whole {
    let i: whole = start
    while i < text_length(s) {
        if byte_at(s, i) == bytev {
            return i
        }
        i = i + 1
    }
    return -1
}

// Position of the " @line:col" suffix (the space before '@'), or -1.
make function at_pos(line: text) -> whole {
    let cand: whole = -1
    let i: whole = 1
    while i < text_length(line) {
        if byte_at(line, i) == 64 and byte_at(line, i - 1) == 32 {
            let j: whole = i + 1
            let ok: truth = true
            let saw_digit: truth = false
            while j < text_length(line) and byte_at(line, j) != 58 {
                let b: whole = byte_at(line, j)
                if b >= 48 and b <= 57 {
                    saw_digit = true
                } else {
                    ok = false
                }
                j = j + 1
            }
            if not ok or not saw_digit or j >= text_length(line) {
                ok = false
            }
            if ok {
                let k: whole = j + 1
                let saw2: truth = false
                while k < text_length(line) {
                    let b2: whole = byte_at(line, k)
                    if b2 >= 48 and b2 <= 57 {
                        saw2 = true
                    } else {
                        ok = false
                    }
                    k = k + 1
                }
                if ok and saw2 {
                    cand = i - 1
                }
            }
        }
        i = i + 1
    }
    return cand
}

make function core_line(line: text) -> text {
    let p: whole = at_pos(text_slice(line, 0, text_length(line)))
    if p >= 0 {
        return text_slice(line, 0, p)
    }
    return text_slice(line, 0, text_length(line))
}

make function src_line_of(line: text) -> whole {
    let p: whole = at_pos(text_slice(line, 0, text_length(line)))
    if p < 0 {
        return 1
    }
    let colon: whole = find_byte_from(text_slice(line, 0, text_length(line)), p, 58)
    return parse_signed(text_slice(line, p + 2, colon - (p + 2)))
}

make function leading_spaces(line: text) -> whole {
    let n: whole = 0
    while n < text_length(line) and byte_at(line, n) == 32 {
        n = n + 1
    }
    return n
}

make function first_word(core: text) -> text {
    let i: whole = 0
    while i < text_length(core) {
        let b: whole = byte_at(core, i)
        if b == 32 or b == 58 {
            break
        }
        i = i + 1
    }
    return text_slice(core, 0, i)
}

make function insert_at(st: list of text, pos: whole, entry: text) -> list of text {
    let out: list of text = []
    let i: whole = 0
    while i < pos {
        list_push(out, st[i])
        i = i + 1
    }
    list_push(out, entry)
    while i < list_length(st) {
        list_push(out, st[i])
        i = i + 1
    }
    return out
}

make function sym_add(st: list of text, name: text, ty: text, initv: whole, movedv: whole, depthv: whole, constv: whole) -> list of text {
    let ns: whole = parse_int(st[5])
    let entry: text = name + "|" + ty + "|" + whole_to_text(initv) + "|" + whole_to_text(movedv) + "|" + whole_to_text(depthv) + "|" + whole_to_text(constv)
    st = insert_at(st, 16 + ns, entry)
    st[5] = whole_to_text(ns + 1)
    return st
}

make function func_add(st: list of text, name: text, ret: text, params: text) -> list of text {
    let ns: whole = parse_int(st[5])
    let nf: whole = parse_int(st[6])
    let entry: text = name + "|" + ret + "|" + params
    st = insert_at(st, 16 + ns + nf, entry)
    st[6] = whole_to_text(nf + 1)
    return st
}

make function sym_find(st: list of text, name: text) -> list of text {
    let ns: whole = parse_int(st[5])
    let i: whole = 0
    while i < ns {
        let entry: text = st[16 + i]
        if field(text_slice(entry, 0, text_length(entry)), 0) == name {
            st[1] = whole_to_text(i)
            return st
        }
        i = i + 1
    }
    st[1] = "-1"
    return st
}

make function func_find(st: list of text, name: text) -> list of text {
    let ns: whole = parse_int(st[5])
    let nf: whole = parse_int(st[6])
    let i: whole = 0
    while i < nf {
        let entry: text = st[16 + ns + i]
        if field(text_slice(entry, 0, text_length(entry)), 0) == name {
            st[1] = whole_to_text(i)
            return st
        }
        i = i + 1
    }
    st[1] = "-1"
    return st
}

make function sym_field(st: list of text, idx: whole, f: whole) -> list of text {
    st[1] = field_n(st[16 + idx], f)
    return st
}

make function func_field(st: list of text, idx: whole, f: whole) -> list of text {
    let ns: whole = parse_int(st[5])
    st[1] = field_n(st[16 + ns + idx], f)
    return st
}

make function sym_set(st: list of text, idx: whole, f: whole, val: text) -> list of text {
    let entry: text = st[16 + idx]
    let f0: text = field_n(text_slice(entry, 0, text_length(entry)), 0)
    let f1: text = field_n(text_slice(entry, 0, text_length(entry)), 1)
    let f2: text = field_n(text_slice(entry, 0, text_length(entry)), 2)
    let f3: text = field_n(text_slice(entry, 0, text_length(entry)), 3)
    let f4: text = field_n(text_slice(entry, 0, text_length(entry)), 4)
    let f5: text = field_n(text_slice(entry, 0, text_length(entry)), 5)
    if f == 0 {
        f0 = val
    } else if f == 1 {
        f1 = val
    } else if f == 2 {
        f2 = val
    } else if f == 3 {
        f3 = val
    } else if f == 4 {
        f4 = val
    } else {
        f5 = val
    }
    st[16 + idx] = f0 + "|" + f1 + "|" + f2 + "|" + f3 + "|" + f4 + "|" + f5
    return st
}

make function line_at(st: list of text, i: whole) -> list of text {
    let base: whole = 16 + parse_int(st[5]) + parse_int(st[6])
    st[1] = st[base + i]
    return st
}

make function truncate_syms(st: list of text, keep_below: whole) -> list of text {
    let ns: whole = parse_int(st[5])
    let nf: whole = parse_int(st[6])
    let nl: whole = parse_int(st[13])
    let out: list of text = []
    let j: whole = 0
    while j < 16 {
        list_push(out, st[j])
        j = j + 1
    }
    let kept: whole = 0
    let i: whole = 0
    while i < ns {
        let entry: text = st[16 + i]
        if parse_signed(field_n(text_slice(entry, 0, text_length(entry)), 4)) < keep_below {
            list_push(out, entry)
            kept = kept + 1
        }
        i = i + 1
    }
    let k: whole = 0
    while k < nf {
        list_push(out, st[16 + ns + k])
        k = k + 1
    }
    let m: whole = 0
    while m < nl {
        list_push(out, st[16 + ns + nf + m])
        m = m + 1
    }
    let tail_start: whole = 16 + ns + nf + nl
    let tk: whole = tail_start
    while tk < list_length(st) {
        list_push(out, st[tk])
        tk = tk + 1
    }
    out[5] = whole_to_text(kept)
    return out
}

make function snap_take(st: list of text) -> list of text {
    let ns: whole = parse_int(st[5])
    let snap: text = ""
    let i: whole = 0
    while i < ns {
        let entry: text = st[16 + i]
        if i > 0 {
            snap = snap + ","
        }
        snap = snap + field_n(text_slice(entry, 0, text_length(entry)), 2) + "|" + field_n(text_slice(entry, 0, text_length(entry)), 3)
        i = i + 1
    }
    st[14] = snap
    return st
}

// i-th "init|moved" pair of a snapshot text, via result slot.
make function snap_at(st: list of text, snap: text, idx: whole) -> list of text {
    let cur: whole = 0
    let start: whole = 0
    let i: whole = 0
    while i < text_length(snap) {
        if byte_at(snap, i) == 44 {
            if cur == idx {
                st[1] = text_slice(snap, start, i - start)
                return st
            }
            cur = cur + 1
            start = i + 1
        }
        i = i + 1
    }
    st[1] = text_slice(snap, start, text_length(snap) - start)
    return st
}

make function snap_restore(st: list of text, snap: text) -> list of text {
    let ns: whole = parse_int(st[5])
    let i: whole = 0
    while i < ns {
        st = snap_at(st, text_slice(snap, 0, text_length(snap)), i)
        let pair: text = st[1]
        let pinit: text = field_n(text_slice(pair, 0, text_length(pair)), 0)
        let pmoved: text = field_n(text_slice(pair, 0, text_length(pair)), 1)
        st = sym_set(st, i, 2, pinit)
        st = sym_set(st, i, 3, pmoved)
        i = i + 1
    }
    return st
}

make function fits_lit(expected: text, lit: text) -> truth {
    if lit == "" {
        return false
    }
    let i: whole = 0
    while i < text_length(lit) {
        let b: whole = byte_at(lit, i)
        if b == 46 {
            return false
        }
        if b == 45 and i == 0 {
            i = i + 1
            continue
        }
        if b < 48 or b > 57 {
            return false
        }
        i = i + 1
    }
    let v: whole = parse_signed(text_slice(lit, 0, text_length(lit)))
    if expected == "fraction" {
        return true
    }
    if expected == "byte" {
        return v >= 0 and v <= 255
    }
    if expected == "small" {
        return v >= -2147483648 and v <= 2147483647
    }
    return expected == "whole"
}

make function compat(st: list of text, expected: text, actual: text, lit: text) -> list of text {
    if expected == actual {
        return st
    }
    if fits_lit(text_slice(expected, 0, text_length(expected)), text_slice(lit, 0, text_length(lit))) {
        return st
    }
    print "ERROR " + st[12]
    exit_with(1)
    return st
}

make function numeric_pair(st: list of text, lt: text, rt2: text, llit: text, rlit: text) -> list of text {
    if lt == rt2 {
        st[1] = lt
        return st
    }
    if fits_lit(text_slice(rt2, 0, text_length(rt2)), text_slice(llit, 0, text_length(llit))) {
        st[1] = rt2
        return st
    }
    if fits_lit(text_slice(lt, 0, text_length(lt)), text_slice(rlit, 0, text_length(rlit))) {
        st[1] = lt
        return st
    }
    print "ERROR " + st[12]
    exit_with(1)
    return st
}

make function mark_moved(st: list of text, name: text) -> list of text {
    if name == "" {
        return st
    }
    st = sym_find(st, text_slice(name, 0, text_length(name)))
    let idx: whole = parse_signed(st[1])
    if idx < 0 {
        return st
    }
    st = sym_field(st, idx, 1)
    let ty: text = st[1]
    if is_owned_type(text_slice(ty, 0, text_length(ty))) {
        st = sym_set(st, idx, 3, "1")
    }
    return st
}

make function param_type_at(csv: text, idx: whole) -> text {
    let cur: whole = 0
    let start: whole = 0
    let i: whole = 0
    while i < text_length(csv) {
        if byte_at(csv, i) == 44 {
            if cur == idx {
                let seg: text = text_slice(csv, start, i - start)
                let colon: whole = find_byte_from(text_slice(seg, 0, text_length(seg)), 0, 58)
                return text_slice(seg, colon + 1, text_length(seg) - (colon + 1))
            }
            cur = cur + 1
            start = i + 1
        }
        i = i + 1
    }
    if cur == idx {
        let seg2: text = text_slice(csv, start, text_length(csv) - start)
        let colon2: whole = find_byte_from(text_slice(seg2, 0, text_length(seg2)), 0, 58)
        return text_slice(seg2, colon2 + 1, text_length(seg2) - (colon2 + 1))
    }
    return ""
}

make function param_count(csv: text) -> whole {
    if csv == "" {
        return 0
    }
    let n: whole = 1
    let i: whole = 0
    while i < text_length(csv) {
        if byte_at(csv, i) == 44 {
            n = n + 1
        }
        i = i + 1
    }
    return n
}

// "nargs|ret|expectedCSV|consumeMask" for the non-polymorphic builtins,
// "" when name is not one of them (list builtins are handled specially).
make function builtin_spec(name: text) -> text {
    if name == "text_length" {
        return "1|whole|text|0"
    }
    if name == "whole_to_text" {
        return "1|text|whole|0"
    }
    if name == "fraction_to_text" {
        return "1|text|fraction|0"
    }
    if name == "byte_at" {
        return "2|whole|text,whole|00"
    }
    if name == "text_of_byte" {
        return "1|text|whole|0"
    }
    if name == "text_slice" {
        return "3|text|text,whole,whole|000"
    }
    if name == "read_file" {
        return "1|text|text|0"
    }
    if name == "write_file" {
        return "2|nothing|text,text|00"
    }
    if name == "arg_count" {
        return "0|whole||"
    }
    if name == "arg_at" {
        return "1|text|whole|0"
    }
    if name == "exit_with" {
        return "1|nothing|whole|0"
    }
    return ""
}

make function lit_is_zero(lit: text) -> truth {
    if lit == "" {
        return false
    }
    let i: whole = 0
    let saw_digit: truth = false
    while i < text_length(lit) {
        let b: whole = byte_at(lit, i)
        if b >= 48 and b <= 57 {
            if b != 48 {
                return false
            }
            saw_digit = true
        } else if b != 46 {
            return false
        }
        i = i + 1
    }
    return saw_digit
}

// Expression checker over the dump expression in st[9] at cursor st[7].
// consume==1 marks a root-variable moved at the end (see header notes).
// On return: st[1]=result type, st[10]=literal info, st[11]=root var.
make function expr_check(st: list of text, consume: whole) -> list of text {
    let myexp: text = text_slice(st[8], 0, text_length(st[8]))
    let xp: whole = parse_int(st[7])
    let textv: text = st[9]
    let n: whole = text_length(textv)
    let b: whole = byte_at(textv, xp)
    let rtype: text = ""
    let rlit: text = ""
    let rroot: text = ""

    if b == 34 {
        let i: whole = xp + 1
        while i < n {
            let ch: whole = byte_at(textv, i)
            if ch == 92 {
                i = i + 2
            } else if ch == 34 {
                break
            } else {
                i = i + 1
            }
        }
        st[7] = whole_to_text(i + 1)
        rtype = "text"
    } else if b >= 48 and b <= 57 {
        let i: whole = xp
        let isfrac: truth = false
        while i < n and byte_at(textv, i) >= 48 and byte_at(textv, i) <= 57 {
            i = i + 1
        }
        if i < n and byte_at(textv, i) == 46 {
            isfrac = true
            i = i + 1
            while i < n and byte_at(textv, i) >= 48 and byte_at(textv, i) <= 57 {
                i = i + 1
            }
        }
        rlit = text_slice(textv, xp, i - xp)
        if isfrac {
            rtype = "fraction"
        } else {
            rtype = "whole"
        }
        st[7] = whole_to_text(i)
    } else if b == 91 {
        st[7] = whole_to_text(xp + 1)
        let elem: text = ""
        if is_list_type(text_slice(myexp, 0, text_length(myexp))) {
            elem = elem_type(text_slice(myexp, 0, text_length(myexp)))
        }
        let first: truth = true
        let cp: whole = parse_int(st[7])
        while byte_at(st[9], cp) != 93 {
            st[8] = text_slice(elem, 0, text_length(elem))
            st = expr_check(st, 1)
            let et: text = st[1]
            let elit: text = st[10]
            if elem == "" {
                elem = et
            } else {
                st = compat(st, text_slice(elem, 0, text_length(elem)), text_slice(et, 0, text_length(et)), text_slice(elit, 0, text_length(elit)))
            }
            first = false
            cp = parse_int(st[7])
            if byte_at(st[9], cp) == 44 {
                st[7] = whole_to_text(cp + 2)
            } else {
                break
            }
            cp = parse_int(st[7])
        }
        let ce: whole = parse_int(st[7])
        if byte_at(st[9], ce) != 93 {
            print "ERROR " + st[12]
            exit_with(1)
        }
        st[7] = whole_to_text(ce + 1)
        if first and elem == "" {
            print "ERROR " + st[12]
            exit_with(1)
        }
        let outerty: text = "list of " + text_slice(elem, 0, text_length(elem))
        st = type_known(st, text_slice(outerty, 0, text_length(outerty)))
        if elem == "" or st[1] != "1" {
            print "ERROR " + st[12]
            exit_with(1)
        }
        rtype = "list of " + elem
    } else if b == 40 {
        if xp + 5 <= n and text_slice(textv, xp + 1, 4) == "not " {
            st[7] = whole_to_text(xp + 5)
            st = expr_check(st, 0)
            let inner_t: text = st[1]
            let cp: whole = parse_int(st[7])
            if byte_at(st[9], cp) != 41 {
                print "ERROR " + st[12]
                exit_with(1)
            }
            st[7] = whole_to_text(cp + 1)
            if inner_t != "truth" {
                print "ERROR " + st[12]
                exit_with(1)
            }
            rtype = "truth"
        } else if xp + 1 < n and byte_at(textv, xp + 1) == 45 {
            st[7] = whole_to_text(xp + 2)
            st = expr_check(st, 0)
            let inner_t2: text = st[1]
            let inner_lit: text = st[10]
            let cp2: whole = parse_int(st[7])
            if byte_at(st[9], cp2) != 41 {
                print "ERROR " + st[12]
                exit_with(1)
            }
            st[7] = whole_to_text(cp2 + 1)
            if not is_num_type(text_slice(inner_t2, 0, text_length(inner_t2))) {
                print "ERROR " + st[12]
                exit_with(1)
            }
            rtype = inner_t2
            if fits_lit("whole", text_slice(inner_lit, 0, text_length(inner_lit))) {
                rlit = "-" + inner_lit
            }
        } else {
            st[7] = whole_to_text(xp + 1)
            st = expr_check(st, 0)
            let lt: text = st[1]
            let llit: text = st[10]
            let lroot: text = st[11]
            let cp3: whole = parse_int(st[7])
            if cp3 + 5 <= n and text_slice(st[9], cp3, 4) == " as " {
                st[7] = whole_to_text(cp3 + 4)
                let tyinfo: text = scan_type(st[9], cp3 + 4)
                let castty: text = field(text_slice(tyinfo, 0, text_length(tyinfo)), 0)
                let tend: whole = parse_signed(field(text_slice(tyinfo, 0, text_length(tyinfo)), 1))
                st[7] = whole_to_text(tend)
                let cp4: whole = parse_int(st[7])
                if byte_at(st[9], cp4) != 41 {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
                st[7] = whole_to_text(cp4 + 1)
                st = is_struct_type(st, text_slice(castty, 0, text_length(castty)))
                let cst: text = st[1]
                st = is_struct_type(st, text_slice(lt, 0, text_length(lt)))
                if cst == "1" or st[1] == "1" {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
                if is_list_type(text_slice(castty, 0, text_length(castty))) or is_list_type(text_slice(lt, 0, text_length(lt))) {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
                if lt == "text" and castty == "text" {
                    rtype = "text"
                } else if is_num_type(text_slice(lt, 0, text_length(lt))) and is_num_type(text_slice(castty, 0, text_length(castty))) {
                    rtype = castty
                } else {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
                rlit = llit
                rroot = lroot
            } else {
                if byte_at(st[9], cp3) != 32 {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
                let ostart: whole = cp3 + 1
                let oend: whole = find_byte_from(st[9], ostart, 32)
                if oend < 0 {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
                let op: text = text_slice(st[9], ostart, oend - ostart)
                st[7] = whole_to_text(oend + 1)
                st = expr_check(st, 0)
                let rt2: text = st[1]
                let rlit2: text = st[10]
                let rroot2: text = st[11]
                let cp5: whole = parse_int(st[7])
                if byte_at(st[9], cp5) != 41 {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
                st[7] = whole_to_text(cp5 + 1)
                if op == "and" or op == "or" {
                    if lt != "truth" or rt2 != "truth" {
                        print "ERROR " + st[12]
                        exit_with(1)
                    }
                    rtype = "truth"
                } else if op == "==" or op == "!=" {
                    if is_list_type(text_slice(lt, 0, text_length(lt))) or is_list_type(text_slice(rt2, 0, text_length(rt2))) {
                        print "ERROR " + st[12]
                        exit_with(1)
                    }
                    if lt == "text" and rt2 == "text" {
                        rtype = "truth"
                    } else if lt == "truth" and rt2 == "truth" {
                        rtype = "truth"
                    } else {
                        st = numeric_pair(st, text_slice(lt, 0, text_length(lt)), text_slice(rt2, 0, text_length(rt2)), text_slice(llit, 0, text_length(llit)), text_slice(rlit2, 0, text_length(rlit2)))
                        rtype = "truth"
                    }
                } else if op == "<" or op == "<=" or op == ">" or op == ">=" {
                    if is_list_type(text_slice(lt, 0, text_length(lt))) or is_list_type(text_slice(rt2, 0, text_length(rt2))) or lt == "text" or rt2 == "text" {
                        print "ERROR " + st[12]
                        exit_with(1)
                    }
                    st = numeric_pair(st, text_slice(lt, 0, text_length(lt)), text_slice(rt2, 0, text_length(rt2)), text_slice(llit, 0, text_length(llit)), text_slice(rlit2, 0, text_length(rlit2)))
                    rtype = "truth"
                } else if op == "+" {
                    if lt == "text" and rt2 == "text" {
                        rtype = "text"
                        st = mark_moved(st, text_slice(lroot, 0, text_length(lroot)))
                        st = mark_moved(st, text_slice(rroot2, 0, text_length(rroot2)))
                    } else if is_list_type(text_slice(lt, 0, text_length(lt))) or is_list_type(text_slice(rt2, 0, text_length(rt2))) or lt == "text" or rt2 == "text" {
                        print "ERROR " + st[12]
                        exit_with(1)
                    } else {
                        st = numeric_pair(st, text_slice(lt, 0, text_length(lt)), text_slice(rt2, 0, text_length(rt2)), text_slice(llit, 0, text_length(llit)), text_slice(rlit2, 0, text_length(rlit2)))
                        let pr: text = st[1]
                        rtype = pr
                    }
                } else {
                    if is_list_type(text_slice(lt, 0, text_length(lt))) or is_list_type(text_slice(rt2, 0, text_length(rt2))) or lt == "text" or rt2 == "text" {
                        print "ERROR " + st[12]
                        exit_with(1)
                    }
                    if op == "%" and (lt == "fraction" or rt2 == "fraction") {
                        print "ERROR " + st[12]
                        exit_with(1)
                    }
                    st = numeric_pair(st, text_slice(lt, 0, text_length(lt)), text_slice(rt2, 0, text_length(rt2)), text_slice(llit, 0, text_length(llit)), text_slice(rlit2, 0, text_length(rlit2)))
                    let pr2: text = st[1]
                    rtype = pr2
                    if (op == "/" or op == "%") and lit_is_zero(text_slice(rlit2, 0, text_length(rlit2))) {
                        print "ERROR " + st[12]
                        exit_with(1)
                    }
                }
            }
        }
    } else if is_alpha(b) or b == 95 {
        let winfo: text = scan_word(text_slice(textv, 0, text_length(textv)), xp)
        let name: text = field(text_slice(winfo, 0, text_length(winfo)), 0)
        let wend: whole = parse_signed(field(text_slice(winfo, 0, text_length(winfo)), 1))
        st[7] = whole_to_text(wend)
        // stage 2.2: a namespace name followed by '.' is a qualified
        // reference `Ns.member` (namespaces have no fields). The member
        // then dispatches like a plain name against ns-scoped tables.
        let cpq: whole = parse_int(st[7])
        if cpq < n and byte_at(textv, cpq) == 46 {
            st = ns_is_registered(st, text_slice(name, 0, text_length(name)))
            if st[1] == "1" {
                let minfo: text = scan_word(text_slice(textv, 0, text_length(textv)), cpq + 1)
                let member: text = field(text_slice(minfo, 0, text_length(minfo)), 0)
                let mend: whole = parse_signed(field(text_slice(minfo, 0, text_length(minfo)), 1))
                name = name + "." + member
                st[7] = whole_to_text(mend)
            }
        }
        let cp6: whole = parse_int(st[7])
        if name == "true" or name == "false" {
            rtype = "truth"
        } else if cp6 < n and byte_at(textv, cp6) == 40 {
            st = check_call(st, name)
            let crt: text = st[1]
            rtype = crt
        } else if cp6 < n and (byte_at(textv, cp6) == 123 or (byte_at(textv, cp6) == 32 and cp6 + 1 < n and byte_at(textv, cp6 + 1) == 123)) {
            let bpos: whole = cp6
            while bpos < n and byte_at(textv, bpos) == 32 {
                bpos = bpos + 1
            }
            st = sym_find(st, "struct:" + text_slice(name, 0, text_length(name)))
            let sidx2: whole = parse_signed(st[1])
            if sidx2 < 0 {
                print "ERROR " + st[12]
                exit_with(1)
            }
            st = sym_field(st, sidx2, 1)
            let scsv: text = st[1]
            st[7] = whole_to_text(bpos + 1)
            let provided: list of text = []
            let cpf: whole = parse_int(st[7])
            while true {
                while cpf < text_length(st[9]) and byte_at(st[9], cpf) == 32 {
                    cpf = cpf + 1
                }
                if byte_at(st[9], cpf) == 125 {
                    break
                }
                let winfo2: text = scan_word(text_slice(st[9], 0, text_length(st[9])), cpf)
                let fname9: text = field(text_slice(winfo2, 0, text_length(winfo2)), 0)
                let wend9: whole = parse_signed(field(text_slice(winfo2, 0, text_length(winfo2)), 1))
                st[7] = whole_to_text(wend9)
                let cpc: whole = parse_int(st[7])
                if byte_at(st[9], cpc) != 58 {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
                st[7] = whole_to_text(cpc + 2)
                st = struct_field_type(st, text_slice(name, 0, text_length(name)), text_slice(fname9, 0, text_length(fname9)))
                let fty9: text = st[1]
                if fty9 == "" {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
                let dup9: truth = false
                let q9: whole = 0
                while q9 < list_length(provided) {
                    if provided[q9] == fname9 {
                        dup9 = true
                    }
                    q9 = q9 + 1
                }
                if dup9 {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
                list_push(provided, fname9)
                st[8] = text_slice(fty9, 0, text_length(fty9))
                let fcons: whole = 0
                if is_owned_type(text_slice(fty9, 0, text_length(fty9))) {
                    fcons = 1
                }
                st = expr_check(st, fcons)
                let fet: text = st[1]
                let elit9: text = st[10]
                st = compat(st, text_slice(fty9, 0, text_length(fty9)), fet, elit9)
                let cpq: whole = parse_int(st[7])
                if byte_at(st[9], cpq) == 44 {
                    st[7] = whole_to_text(cpq + 2)
                } else {
                    break
                }
                cpf = parse_int(st[7])
            }
            let cpe: whole = parse_int(st[7])
            while cpe < text_length(st[9]) and byte_at(st[9], cpe) == 32 {
                cpe = cpe + 1
            }
            if byte_at(st[9], cpe) != 125 {
                print "ERROR " + st[12]
                exit_with(1)
            }
            st[7] = whole_to_text(cpe + 1)
            let pp11: whole = 0
            while pp11 < text_length(scsv) {
                let se11: whole = find_byte_from(text_slice(scsv, 0, text_length(scsv)), pp11, 44)
                if se11 < 0 {
                    se11 = text_length(scsv)
                }
                let sg11: text = text_slice(scsv, pp11, se11 - pp11)
                let co11: whole = find_byte_from(text_slice(sg11, 0, text_length(sg11)), 0, 58)
                let fn11: text = text_slice(sg11, 0, co11)
                let has9: truth = false
                let q11: whole = 0
                while q11 < list_length(provided) {
                    if provided[q11] == fn11 {
                        has9 = true
                    }
                    q11 = q11 + 1
                }
                if not has9 {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
                pp11 = se11 + 1
            }
            rtype = name
        } else {
            if find_byte_from(text_slice(name, 0, text_length(name)), 0, 46) >= 0 {
                // stage 2.2: constants are NOT reachable through a namespace
                // (and neither are functions/structs used as bare values)
                print "ERROR " + st[12]
                exit_with(1)
            }
            st = sym_find(st, text_slice(name, 0, text_length(name)))
            let vidx: whole = parse_signed(st[1])
            if vidx < 0 and text_length(st[15]) > 0 {
                // inside a namespaced import the file's own constants are in
                // scope under their bare names
                let nskey: text = st[15] + "." + text_slice(name, 0, text_length(name))
                st = sym_find(st, nskey)
                vidx = parse_signed(st[1])
            }
            if vidx < 0 {
                print "ERROR " + st[12]
                exit_with(1)
            }
            st = sym_field(st, vidx, 1)
            let vty: text = st[1]
            st = sym_field(st, vidx, 2)
            let vinit: text = st[1]
            st = sym_field(st, vidx, 3)
            let vmoved: text = st[1]
            if vinit != "1" or vmoved == "1" {
                print "ERROR " + st[12]
                exit_with(1)
            }
            rtype = vty
            rroot = name
        }
    } else {
        print "ERROR " + st[12]
        exit_with(1)
    }

    // postfix indexing (applies to primaries, calls, parenthesised exprs)
    while true {
        let pp: whole = parse_int(st[7])
        if pp < text_length(st[9]) and byte_at(st[9], pp) == 91 {
            st[7] = whole_to_text(pp + 1)
            st[8] = "whole"
            st = expr_check(st, 0)
            let it: text = st[1]
            let ilit: text = st[10]
            if it != "whole" and not fits_lit("whole", text_slice(ilit, 0, text_length(ilit))) {
                print "ERROR " + st[12]
                exit_with(1)
            }
            let pc: whole = parse_int(st[7])
            if byte_at(st[9], pc) != 93 {
                print "ERROR " + st[12]
                exit_with(1)
            }
            st[7] = whole_to_text(pc + 1)
            if not is_list_type(text_slice(rtype, 0, text_length(rtype))) {
                print "ERROR " + st[12]
                exit_with(1)
            }
            rtype = elem_type(text_slice(rtype, 0, text_length(rtype)))
            rlit = ""
            rroot = ""
        } else if pp < text_length(st[9]) and byte_at(st[9], pp) == 46 {
            st[7] = whole_to_text(pp + 1)
            let winfo3: text = scan_word(text_slice(st[9], 0, text_length(st[9])), pp + 1)
            let fname3: text = field(text_slice(winfo3, 0, text_length(winfo3)), 0)
            let wend3: whole = parse_signed(field(text_slice(winfo3, 0, text_length(winfo3)), 1))
            st[7] = whole_to_text(wend3)
            st = struct_field_type(st, text_slice(rtype, 0, text_length(rtype)), text_slice(fname3, 0, text_length(fname3)))
            let fty3: text = st[1]
            if fty3 == "" {
                print "ERROR " + st[12]
                exit_with(1)
            }
            rtype = fty3
            rlit = ""
            rroot = ""
        } else {
            break
        }
    }

    if consume == 1 and rroot != "" {
        st = mark_moved(st, text_slice(rroot, 0, text_length(rroot)))
    }
    st[1] = rtype
    st[10] = rlit
    st[11] = rroot
    return st
}

// Call checking. Cursor is at '(' on entry (st[9]/st[7]); result type
// lands in st[1]. Handles polymorphic list builtins specially.
make function check_call(st: list of text, name: text) -> list of text {
    let is_len: truth = name == "list_length"
    let is_get: truth = name == "list_get"
    let is_push: truth = name == "list_push"
    let is_clone: truth = name == "list_clone"
    let spec: text = ""
    if not is_len and not is_get and not is_push and not is_clone {
        spec = builtin_spec(text_slice(name, 0, text_length(name)))
    }

    // resolve expected args / result for generic calls first
    let want: whole = -1
    let ret: text = ""
    let exps: text = ""
    let func_params: text = ""
    if spec != "" {
        want = parse_signed(field(text_slice(spec, 0, text_length(spec)), 0))
        ret = field(text_slice(spec, 0, text_length(spec)), 1)
        exps = field(text_slice(spec, 0, text_length(spec)), 2)
    } else if not is_len and not is_get and not is_push and not is_clone {
        st = func_find(st, text_slice(name, 0, text_length(name)))
        let fidx: whole = parse_signed(st[1])
        if fidx < 0 and text_length(st[15]) > 0 {
            // bare call inside a namespaced import: resolve against that
            // namespace's functions
            let nskey2: text = st[15] + "." + text_slice(name, 0, text_length(name))
            st = func_find(st, nskey2)
            fidx = parse_signed(st[1])
        }
        if fidx < 0 {
            print "ERROR " + st[12]
            exit_with(1)
        }
        st = func_field(st, fidx, 1)
        ret = st[1]
        st = func_field(st, fidx, 2)
        func_params = st[1]
        want = param_count(text_slice(func_params, 0, text_length(func_params)))
        exps = ""
    }

    // cursor past '('
    let xp: whole = parse_int(st[7])
    st[7] = whole_to_text(xp + 1)

    if is_len or is_clone or is_get or is_push {
        // first argument: a list, borrowed
        st[8] = ""
        st = expr_check(st, 0)
        let at1: text = st[1]
        let a1root: text = st[11]
        if not is_list_type(text_slice(at1, 0, text_length(at1))) {
            print "ERROR " + st[12]
            exit_with(1)
        }
        let elem: text = elem_type(text_slice(at1, 0, text_length(at1)))
        if is_len {
            ret = "whole"
        } else if is_clone {
            ret = at1
        } else if is_get {
            ret = elem
            let c1: whole = parse_int(st[7])
            if byte_at(st[9], c1) != 44 {
                print "ERROR " + st[12]
                exit_with(1)
            }
            st[7] = whole_to_text(c1 + 2)
            st[8] = "whole"
            st = expr_check(st, 0)
            let it2: text = st[1]
            let ilit2: text = st[10]
            if it2 != "whole" and not fits_lit("whole", text_slice(ilit2, 0, text_length(ilit2))) {
                print "ERROR " + st[12]
                exit_with(1)
            }
        } else {
            if a1root == "" {
                print "ERROR " + st[12]
                exit_with(1)
            }
            let c2: whole = parse_int(st[7])
            if byte_at(st[9], c2) != 44 {
                print "ERROR " + st[12]
                exit_with(1)
            }
            st[7] = whole_to_text(c2 + 2)
            st[8] = text_slice(elem, 0, text_length(elem))
            let cons2: whole = 0
            if elem == "text" {
                cons2 = 1
            }
            st = expr_check(st, cons2)
            let at2: text = st[1]
            let elit2: text = st[10]
            st = compat(st, text_slice(elem, 0, text_length(elem)), text_slice(at2, 0, text_length(at2)), text_slice(elit2, 0, text_length(elit2)))
            ret = "nothing"
        }
    } else {
        let mask: text = ""
        if spec != "" {
            mask = field(text_slice(spec, 0, text_length(spec)), 3)
        }
        let argc: whole = 0
        let cp: whole = parse_int(st[7])
        if byte_at(st[9], cp) != 41 {
            while true {
                let exp: text = ""
                let cons: whole = 0
                if spec != "" {
                    exp = param_type_at(text_slice(exps, 0, text_length(exps)), argc)
                    if argc < text_length(mask) and byte_at(mask, argc) == 49 {
                        cons = 1
                    }
                } else {
                    exp = param_type_at(text_slice(func_params, 0, text_length(func_params)), argc)
                    if is_owned_type(text_slice(exp, 0, text_length(exp))) {
                        cons = 1
                    }
                }
                st[8] = text_slice(exp, 0, text_length(exp))
                st = expr_check(st, cons)
                let at: text = st[1]
                let alit: text = st[10]
                if exp != "" {
                    st = compat(st, text_slice(exp, 0, text_length(exp)), text_slice(at, 0, text_length(at)), text_slice(alit, 0, text_length(alit)))
                }
                argc = argc + 1
                let cq: whole = parse_int(st[7])
                if byte_at(st[9], cq) == 44 {
                    st[7] = whole_to_text(cq + 2)
                } else {
                    break
                }
            }
        }
        if argc != want {
            print "ERROR " + st[12]
            exit_with(1)
        }
    }

    let ce: whole = parse_int(st[7])
    if byte_at(st[9], ce) != 41 {
        print "ERROR " + st[12]
        exit_with(1)
    }
    st[7] = whole_to_text(ce + 1)
    st[1] = ret
    return st
}

// Runs expr_check on a standalone dump-expression text. expectedSlice is
// a type string ("" = none). Result type/lit/root end in slots 1/10/11;
// the type is also copied to st[2] scratch by callers as needed.
make function check_expr_text(st: list of text, exprtext: text, expected: text, consume: whole) -> list of text {
    st[9] = exprtext
    st[7] = "0"
    st[8] = expected
    st = expr_check(st, consume)
    return st
}

make function sym_dup_at_depth(st: list of text, name: text, depth: whole) -> list of text {
    let ns: whole = parse_int(st[5])
    let i: whole = 0
    while i < ns {
        let entry: text = st[16 + i]
        if field_n(text_slice(entry, 0, text_length(entry)), 0) == name and parse_signed(field_n(text_slice(entry, 0, text_length(entry)), 4)) == depth {
            st[1] = "1"
            return st
        }
        i = i + 1
    }
    st[1] = "0"
    return st
}

// Merge branch snapshots into live syms. Slots: result unused.
make function merge_snap(st: list of text, before_s: text, then_s: text, else_s: text, has_else: whole, then_ret: whole, else_ret: whole) -> list of text {
    let ns: whole = parse_int(st[5])
    let i: whole = 0
    while i < ns {
        st = snap_at(st, text_slice(before_s, 0, text_length(before_s)), i)
        let bpair: text = st[1]
        let binit: text = field_n(text_slice(bpair, 0, text_length(bpair)), 0)
        let bmoved: text = field_n(text_slice(bpair, 0, text_length(bpair)), 1)
        st = snap_at(st, text_slice(then_s, 0, text_length(then_s)), i)
        let tpair: text = st[1]
        let tinit: text = field_n(text_slice(tpair, 0, text_length(tpair)), 0)
        let tmoved: text = field_n(text_slice(tpair, 0, text_length(tpair)), 1)
        let newinit: text = text_slice(binit, 0, text_length(binit))
        let newmoved: text = text_slice(bmoved, 0, text_length(bmoved))
        if has_else == 1 {
            st = snap_at(st, text_slice(else_s, 0, text_length(else_s)), i)
            let epair: text = st[1]
            let einit: text = field_n(text_slice(epair, 0, text_length(epair)), 0)
            let emoved: text = field_n(text_slice(epair, 0, text_length(epair)), 1)
            if then_ret == 1 and else_ret == 1 {
                newinit = text_slice(binit, 0, text_length(binit))
                newmoved = text_slice(bmoved, 0, text_length(bmoved))
            } else {
                if tinit == "1" and einit == "1" {
                    newinit = "1"
                } else {
                    newinit = "0"
                }
                if tmoved == "1" or emoved == "1" {
                    newmoved = "1"
                } else {
                    newmoved = "0"
                }
            }
        } else if then_ret == 1 {
            newinit = text_slice(binit, 0, text_length(binit))
            newmoved = text_slice(bmoved, 0, text_length(bmoved))
        } else {
            newinit = text_slice(binit, 0, text_length(binit))
            if bmoved == "1" or tmoved == "1" {
                newmoved = "1"
            } else {
                newmoved = "0"
            }
        }
        st = sym_set(st, i, 2, newinit)
        st = sym_set(st, i, 3, newmoved)
        i = i + 1
    }
    return st
}

make function check_block(st: list of text, ind: whole) -> list of text {
    let block_ret: whole = 0
    while true {
        let cur: whole = parse_int(st[0])
        if cur >= parse_int(st[13]) {
            break
        }
        st = line_at(st, cur)
        let line: text = st[1]
        if leading_spaces(text_slice(line, 0, text_length(line))) != ind {
            break
        }
        if ind == 0 {
            let core0: text = core_line(text_slice(line, 0, text_length(line)))
            let tag0: text = first_word(text_slice(core0, 0, text_length(core0)))
            if tag0 == "CONST" or tag0 == "FUNC" or tag0 == "MAIN" {
                break
            }
        }
        st = check_stmt(st, ind)
        if st[1] == "1" {
            block_ret = 1
            while parse_int(st[0]) < parse_int(st[13]) {
                let cc: whole = parse_int(st[0])
                st = line_at(st, cc)
                let rest: text = st[1]
                if leading_spaces(text_slice(rest, 0, text_length(rest))) < ind {
                    break
                }
                if ind == 0 {
                    let rcore: text = core_line(text_slice(rest, 0, text_length(rest)))
                    let rtag: text = first_word(text_slice(rcore, 0, text_length(rcore)))
                    if rtag == "CONST" or rtag == "FUNC" or rtag == "MAIN" {
                        break
                    }
                }
                st[0] = whole_to_text(cc + 1)
            }
            break
        }
    }
    let keep: whole = parse_int(st[4])
    st = truncate_syms(st, keep)
    if block_ret == 1 {
        st[1] = "1"
    } else {
        st[1] = "0"
    }
    return st
}

make function check_stmt(st: list of text, ind: whole) -> list of text {
    let cur: whole = parse_int(st[0])
    st = line_at(st, cur)
    let rawline: text = st[1]
    st[12] = whole_to_text(src_line_of(text_slice(rawline, 0, text_length(rawline))))
    let core: text = text_slice(core_line(text_slice(rawline, 0, text_length(rawline))), ind, text_length(core_line(text_slice(rawline, 0, text_length(rawline)))) - ind)
    let tag: text = first_word(text_slice(core, 0, text_length(core)))
    let rets: whole = 0

    if tag == "LET" {
        st[0] = whole_to_text(cur + 1)
        let rest: text = text_slice(core, 4, text_length(core) - 4)
        let colon: whole = find_byte_from(text_slice(rest, 0, text_length(rest)), 0, 58)
        let name: text = text_slice(rest, 0, colon)
        let tyinfo: text = scan_type(text_slice(rest, 0, text_length(rest)), colon + 1)
        let ty: text = field(text_slice(tyinfo, 0, text_length(tyinfo)), 0)
        let tend: whole = parse_signed(field(text_slice(tyinfo, 0, text_length(tyinfo)), 1))
        st = type_known(st, text_slice(ty, 0, text_length(ty)))
        if st[1] != "1" {
            print "ERROR " + st[12]
            exit_with(1)
        }
        let depthv: whole = parse_int(st[4])
        st = sym_dup_at_depth(st, text_slice(name, 0, text_length(name)), depthv)
        if st[1] == "1" {
            print "ERROR " + st[12]
            exit_with(1)
        }
        let has_init: whole = 0
        if tend < text_length(rest) {
            has_init = 1
            let exprtext: text = text_slice(rest, tend + 3, text_length(rest) - (tend + 3))
            st = check_expr_text(st, text_slice(exprtext, 0, text_length(exprtext)), text_slice(ty, 0, text_length(ty)), 1)
            let at: text = st[1]
            let alit: text = st[10]
            st = compat(st, text_slice(ty, 0, text_length(ty)), text_slice(at, 0, text_length(at)), text_slice(alit, 0, text_length(alit)))
        }
        st = sym_add(st, name, ty, has_init, 0, depthv, 0)
    } else if tag == "ASSIGN" {
        st[0] = whole_to_text(cur + 1)
        let sep: whole = find_byte_from(text_slice(core, 0, text_length(core)), 7, 61)
        let name2: text = text_slice(core, 7, sep - 1 - 7)
        let exprtext2: text = text_slice(core, sep + 2, text_length(core) - (sep + 2))
        st = sym_find(st, text_slice(name2, 0, text_length(name2)))
        let aidx: whole = parse_signed(st[1])
        if aidx < 0 {
            print "ERROR " + st[12]
            exit_with(1)
        }
        st = sym_field(st, aidx, 5)
        if st[1] == "1" {
            print "ERROR " + st[12]
            exit_with(1)
        }
        st = sym_field(st, aidx, 1)
        let aty: text = st[1]
        let cons: whole = 1
        if exprtext2 == name2 {
            cons = 0
        }
        let etext_copy: text = text_slice(exprtext2, 0, text_length(exprtext2))
        st = check_expr_text(st, text_slice(etext_copy, 0, text_length(etext_copy)), text_slice(aty, 0, text_length(aty)), cons)
        let avt: text = st[1]
        let alit2: text = st[10]
        st = compat(st, text_slice(aty, 0, text_length(aty)), text_slice(avt, 0, text_length(avt)), text_slice(alit2, 0, text_length(alit2)))
        st = sym_set(st, aidx, 2, "1")
        st = sym_set(st, aidx, 3, "0")
    } else if tag == "INDEX_ASSIGN" {
        st[0] = whole_to_text(cur + 1)
        let bopen: whole = find_byte_from(text_slice(core, 0, text_length(core)), 13, 91)
        let iname: text = text_slice(core, 13, bopen - 13)
        let depthscan: whole = bopen + 1
        let lvl: whole = 1
        while lvl > 0 and depthscan < text_length(core) {
            let bb: whole = byte_at(core, depthscan)
            if bb == 34 {
                depthscan = depthscan + 1
                while depthscan < text_length(core) and byte_at(core, depthscan) != 34 {
                    if byte_at(core, depthscan) == 92 {
                        depthscan = depthscan + 1
                    }
                    depthscan = depthscan + 1
                }
            } else if bb == 91 {
                lvl = lvl + 1
            } else if bb == 93 {
                lvl = lvl - 1
            }
            depthscan = depthscan + 1
        }
        let bclose: whole = depthscan - 1
        let idxtext: text = text_slice(core, bopen + 1, bclose - (bopen + 1))
        let valtext: text = text_slice(core, bclose + 4, text_length(core) - (bclose + 4))
        st = sym_find(st, text_slice(iname, 0, text_length(iname)))
        let iidx: whole = parse_signed(st[1])
        if iidx < 0 {
            print "ERROR " + st[12]
            exit_with(1)
        }
        st = sym_field(st, iidx, 5)
        if st[1] == "1" {
            print "ERROR " + st[12]
            exit_with(1)
        }
        st = sym_field(st, iidx, 1)
        let ity: text = st[1]
        st = sym_field(st, iidx, 2)
        let iinit: text = st[1]
        st = sym_field(st, iidx, 3)
        let imoved: text = st[1]
        if iinit != "1" or imoved == "1" or not is_list_type(text_slice(ity, 0, text_length(ity))) {
            print "ERROR " + st[12]
            exit_with(1)
        }
        let ielem: text = elem_type(text_slice(ity, 0, text_length(ity)))
        st = check_expr_text(st, text_slice(idxtext, 0, text_length(idxtext)), "whole", 0)
        let iit: text = st[1]
        let ilit: text = st[10]
        if iit != "whole" and not fits_lit("whole", text_slice(ilit, 0, text_length(ilit))) {
            print "ERROR " + st[12]
            exit_with(1)
        }
        let icons: whole = 0
        if ielem == "text" {
            icons = 1
        }
        st = check_expr_text(st, text_slice(valtext, 0, text_length(valtext)), text_slice(ielem, 0, text_length(ielem)), icons)
        let ivt: text = st[1]
        let ilit2: text = st[10]
        st = compat(st, text_slice(ielem, 0, text_length(ielem)), text_slice(ivt, 0, text_length(ivt)), text_slice(ilit2, 0, text_length(ilit2)))
    } else if tag == "FIELD_ASSIGN" {
        st[0] = whole_to_text(cur + 1)
        let restfa: text = text_slice(core, 13, text_length(core) - 13)
        let sepfa: whole = find_byte_from(text_slice(restfa, 0, text_length(restfa)), 0, 61)
        let pathfa: text = text_slice(restfa, 0, sepfa - 1)
        let valfa: text = text_slice(restfa, sepfa + 2, text_length(restfa) - (sepfa + 2))
        let dotfa: whole = find_byte_from(text_slice(pathfa, 0, text_length(pathfa)), 0, 46)
        let rootfa: text = text_slice(pathfa, 0, dotfa)
        st = sym_find(st, text_slice(rootfa, 0, text_length(rootfa)))
        let faidx: whole = parse_signed(st[1])
        if faidx < 0 {
            print "ERROR " + st[12]
            exit_with(1)
        }
        st = sym_field(st, faidx, 5)
        if st[1] == "1" {
            print "ERROR " + st[12]
            exit_with(1)
        }
        st = sym_field(st, faidx, 1)
        let curfa: text = st[1]
        st = sym_field(st, faidx, 2)
        let finit: text = st[1]
        st = sym_field(st, faidx, 3)
        let fmoved: text = st[1]
        if finit != "1" or fmoved == "1" {
            print "ERROR " + st[12]
            exit_with(1)
        }
        let ppos: whole = dotfa + 1
        while ppos < text_length(pathfa) {
            let pend: whole = find_byte_from(text_slice(pathfa, 0, text_length(pathfa)), ppos, 46)
            if pend < 0 {
                pend = text_length(pathfa)
            }
            let fseg: text = text_slice(pathfa, ppos, pend - ppos)
            st = struct_field_type(st, text_slice(curfa, 0, text_length(curfa)), text_slice(fseg, 0, text_length(fseg)))
            let ftyfa: text = st[1]
            if ftyfa == "" {
                print "ERROR " + st[12]
                exit_with(1)
            }
            curfa = ftyfa
            ppos = pend + 1
        }
        let facons: whole = 0
        if is_owned_type(text_slice(curfa, 0, text_length(curfa))) {
            facons = 1
        }
        st = check_expr_text(st, valfa, text_slice(curfa, 0, text_length(curfa)), facons)
        let favt: text = st[1]
        let falit: text = st[10]
        st = compat(st, text_slice(curfa, 0, text_length(curfa)), favt, falit)
    } else if tag == "IF" {
        let condtext: text = text_slice(core, 3, text_length(core) - 3)
        st = check_expr_text(st, text_slice(condtext, 0, text_length(condtext)), "truth", 0)
        let ct: text = st[1]
        if ct != "truth" {
            print "ERROR " + st[12]
            exit_with(1)
        }
        st = snap_take(st)
        let before_s: text = st[14]
        let sd1: whole = parse_int(st[4])
        st[4] = whole_to_text(sd1 + 1)
        st[0] = whole_to_text(cur + 1)
        st = check_block(st, ind + 2)
        let then_ret: whole = 0
        if st[1] == "1" {
            then_ret = 1
        }
        st = snap_take(st)
        let then_s: text = st[14]
        let sd2: whole = parse_int(st[4])
        st[4] = whole_to_text(sd2 - 1)
        let has_else: whole = 0
        let else_ret: whole = 0
        let else_s: text = ""
        let cnow: whole = parse_int(st[0])
        if cnow < parse_int(st[13]) {
            st = line_at(st, cnow)
            let nline: text = st[1]
            if leading_spaces(text_slice(nline, 0, text_length(nline))) == ind {
                let ncore: text = text_slice(core_line(text_slice(nline, 0, text_length(nline))), ind, text_length(core_line(text_slice(nline, 0, text_length(nline)))) - ind)
                if ncore == "ELSEIF" {
                    has_else = 1
                    st[0] = whole_to_text(cnow + 1)
                    st = snap_restore(st, text_slice(before_s, 0, text_length(before_s)))
                    let sd3: whole = parse_int(st[4])
                    st[4] = whole_to_text(sd3 + 1)
                    st = check_stmt(st, ind + 2)
                    if st[1] == "1" {
                        else_ret = 1
                    }
                    let sd4: whole = parse_int(st[4])
                    st[4] = whole_to_text(sd4 - 1)
                    st = snap_take(st)
                    else_s = st[14]
                } else if ncore == "ELSE" {
                    has_else = 1
                    st[0] = whole_to_text(cnow + 1)
                    st = snap_restore(st, text_slice(before_s, 0, text_length(before_s)))
                    let sd3b: whole = parse_int(st[4])
                    st[4] = whole_to_text(sd3b + 1)
                    st = check_block(st, ind + 2)
                    if st[1] == "1" {
                        else_ret = 1
                    }
                    let sd4b: whole = parse_int(st[4])
                    st[4] = whole_to_text(sd4b - 1)
                    st = snap_take(st)
                    else_s = st[14]
                }
            }
        }
        st = merge_snap(st, before_s, then_s, else_s, has_else, then_ret, else_ret)
        if has_else == 1 and then_ret == 1 and else_ret == 1 {
            rets = 1
        }
    } else if tag == "WHILE" {
        let wline: whole = parse_signed(st[12])
        let condtext2: text = text_slice(core, 6, text_length(core) - 6)
        st = check_expr_text(st, text_slice(condtext2, 0, text_length(condtext2)), "truth", 0)
        let ct2: text = st[1]
        if ct2 != "truth" {
            print "ERROR " + st[12]
            exit_with(1)
        }
        st = snap_take(st)
        let before_s2: text = st[14]
        let ld: whole = parse_int(st[3])
        st[3] = whole_to_text(ld + 1)
        let sd5: whole = parse_int(st[4])
        st[4] = whole_to_text(sd5 + 1)
        st[0] = whole_to_text(cur + 1)
        st = check_block(st, ind + 2)
        let sd6: whole = parse_int(st[4])
        st[4] = whole_to_text(sd6 - 1)
        let ld2: whole = parse_int(st[3])
        st[3] = whole_to_text(ld2 - 1)
        st = snap_take(st)
        let after_s2: text = st[14]
        let ns: whole = parse_int(st[5])
        let li: whole = 0
        while li < ns {
            st = snap_at(st, text_slice(before_s2, 0, text_length(before_s2)), li)
            let bpr: text = st[1]
            st = snap_at(st, text_slice(after_s2, 0, text_length(after_s2)), li)
            let apr: text = st[1]
            st = sym_field(st, li, 1)
            let sty: text = st[1]
            if is_owned_type(text_slice(sty, 0, text_length(sty))) and field(text_slice(apr, 0, text_length(apr)), 1) == "1" and field(text_slice(bpr, 0, text_length(bpr)), 1) != "1" {
                print "ERROR " + whole_to_text(wline)
                exit_with(1)
            }
            li = li + 1
        }
        st = merge_snap(st, before_s2, after_s2, "", 0, 0, 0)
    } else if tag == "RETURN" {
        st[0] = whole_to_text(cur + 1)
        let ret_ty: text = st[2]
        if ret_ty == "nothing" {
            if text_length(core) > 6 {
                print "ERROR " + st[12]
                exit_with(1)
            }
        } else {
            if text_length(core) <= 6 {
                print "ERROR " + st[12]
                exit_with(1)
            }
            let rtext: text = text_slice(core, 7, text_length(core) - 7)
            let rcons: whole = 0
            if is_owned_type(text_slice(ret_ty, 0, text_length(ret_ty))) {
                rcons = 1
            }
            st = check_expr_text(st, text_slice(rtext, 0, text_length(rtext)), text_slice(ret_ty, 0, text_length(ret_ty)), rcons)
            let rvt: text = st[1]
            let rlit3: text = st[10]
            st = compat(st, text_slice(ret_ty, 0, text_length(ret_ty)), text_slice(rvt, 0, text_length(rvt)), text_slice(rlit3, 0, text_length(rlit3)))
        }
        rets = 1
    } else if tag == "PRINT" {
        st[0] = whole_to_text(cur + 1)
        let ptext: text = text_slice(core, 6, text_length(core) - 6)
        st = check_expr_text(st, text_slice(ptext, 0, text_length(ptext)), "", 0)
        let pt: text = st[1]
        st = is_struct_type(st, text_slice(pt, 0, text_length(pt)))
        if pt == "nothing" or is_list_type(text_slice(pt, 0, text_length(pt))) or st[1] == "1" {
            print "ERROR " + st[12]
            exit_with(1)
        }
    } else if tag == "BREAK" {
        st[0] = whole_to_text(cur + 1)
        if parse_int(st[3]) == 0 {
            print "ERROR " + st[12]
            exit_with(1)
        }
    } else if tag == "CONTINUE" {
        st[0] = whole_to_text(cur + 1)
        if parse_int(st[3]) == 0 {
            print "ERROR " + st[12]
            exit_with(1)
        }
    } else if tag == "EXPR" {
        st[0] = whole_to_text(cur + 1)
        let etext2: text = text_slice(core, 5, text_length(core) - 5)
        st = check_expr_text(st, text_slice(etext2, 0, text_length(etext2)), "", 0)
    } else {
        print "ERROR " + st[12]
        exit_with(1)
    }

    let ps2: whole = parse_int(st[0])
    if rets == 1 {
        st[1] = "1"
    } else {
        st[1] = "0"
    }
    return st
}

make function const_value_ok(textv: text, pos: whole) -> truth {
    if pos >= text_length(textv) {
        return false
    }
    let b: whole = byte_at(textv, pos)
    if b == 34 {
        let i: whole = pos + 1
        while i < text_length(textv) {
            if byte_at(textv, i) == 92 {
                i = i + 2
            } else if byte_at(textv, i) == 34 {
                return true
            } else {
                i = i + 1
            }
        }
        return false
    }
    if b >= 48 and b <= 57 {
        return true
    }
    if pos + 4 <= text_length(textv) and text_slice(textv, pos, 4) == "true" {
        return true
    }
    if pos + 5 <= text_length(textv) and text_slice(textv, pos, 5) == "false" {
        return true
    }
    if b == 40 and pos + 1 < text_length(textv) and byte_at(textv, pos + 1) == 45 {
        return const_value_ok(text_slice(textv, 0, text_length(textv)), pos + 2)
    }
    if b == 40 {
        let close: whole = text_length(textv) - 1
        if close > pos and byte_at(textv, close) == 41 {
            let aspos: whole = find_byte_from(text_slice(textv, 0, text_length(textv)), pos, 32)
            if aspos > 0 and text_slice(textv, aspos, 4) == " as " {
                return const_value_ok(text_slice(textv, pos + 1, aspos - (pos + 1)), 0)
            }
        }
    }
    return false
}

make function is_reserved_name(name: text) -> truth {
    let names: list of text = ["text_length", "whole_to_text", "fraction_to_text", "list_length", "list_get", "list_push", "list_clone", "byte_at", "text_of_byte", "text_slice", "read_file", "write_file", "arg_count", "arg_at", "exit_with"]
    let i: whole = 0
    while i < list_length(names) {
        if names[i] == name {
            return true
        }
        i = i + 1
    }
    return false
}

make function check_program(st: list of text) -> list of text {
    let nl: whole = parse_int(st[13])
    let mains: whole = 0
    let struct_lines: list of text = []

    // stage 2.2 namespace member table (records ride beyond the dump lines)
    let ns_names: list of text = []
    let ns_lines: list of text = []
    let ns_const_recs: list of text = []
    let ns_func_recs: list of text = []
    st = nsrec_count(st)
    let nrec: whole = parse_int(st[1])
    let ri3: whole = 0
    while ri3 < nrec {
        st = nsrec_at(st, ri3)
        let rec: text = st[1]
        let nkind: text = field_n(text_slice(rec, 0, text_length(rec)), 2)
        if nkind == "ns" {
            list_push(ns_names, field_n(text_slice(rec, 0, text_length(rec)), 1))
            list_push(ns_lines, field_n(text_slice(rec, 0, text_length(rec)), 3))
        } else if nkind == "const" {
            list_push(ns_const_recs, field_n(text_slice(rec, 0, text_length(rec)), 1) + "|" + field_n(text_slice(rec, 0, text_length(rec)), 3))
        } else if nkind == "func" {
            list_push(ns_func_recs, field_n(text_slice(rec, 0, text_length(rec)), 1) + "|" + field_n(text_slice(rec, 0, text_length(rec)), 3))
        }
        ri3 = ri3 + 1
    }
    // count CONST/FUNC dump lines so the trailing ns ones can be told apart
    // (the dump lists globals first, then namespaced decls — C dump order)
    let total_consts: whole = 0
    let total_funcs: whole = 0
    let ci2: whole = 1
    while ci2 < nl {
        st = line_at(st, ci2)
        let lnc: text = st[1]
        if leading_spaces(text_slice(lnc, 0, text_length(lnc))) == 0 {
            let tagc: text = first_word(core_line(text_slice(lnc, 0, text_length(lnc))))
            if tagc == "CONST" {
                total_consts = total_consts + 1
            } else if tagc == "FUNC" {
                total_funcs = total_funcs + 1
            }
        }
        ci2 = ci2 + 1
    }

    // pass 1: constants (checked in order) and function registrations
    let const_idx: whole = 0
    let func_idx: whole = 0
    let cur: whole = 1
    while cur < nl {
        st = line_at(st, cur)
        let line: text = st[1]
        if leading_spaces(text_slice(line, 0, text_length(line))) == 0 {
            let core: text = core_line(text_slice(line, 0, text_length(line)))
            let tag: text = first_word(text_slice(core, 0, text_length(core)))
            st[12] = whole_to_text(src_line_of(text_slice(line, 0, text_length(line))))
            if tag == "STRUCT" {
                let rest_s: text = text_slice(core, 7, text_length(core) - 7)
                let winfo_s: text = scan_type_word(text_slice(rest_s, 0, text_length(rest_s)), 0)
                let sname: text = field(text_slice(winfo_s, 0, text_length(winfo_s)), 0)
                let wend_s: whole = parse_signed(field(text_slice(winfo_s, 0, text_length(winfo_s)), 1))
                let fields_raw: text = ""
                if wend_s + 1 < text_length(rest_s) {
                    fields_raw = text_slice(rest_s, wend_s + 1, text_length(rest_s) - (wend_s + 1))
                }
                st = sym_find(st, "struct:" + text_slice(sname, 0, text_length(sname)))
                if parse_signed(st[1]) >= 0 {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
                st = sym_add(st, "struct:" + text_slice(sname, 0, text_length(sname)), text_slice(fields_raw, 0, text_length(fields_raw)), 1, 0, 0, 0)
                list_push(struct_lines, sname + "|" + st[12])
            } else if tag == "CONST" {
                let rest: text = text_slice(core, 6, text_length(core) - 6)
                let winfo: text = scan_word(text_slice(rest, 0, text_length(rest)), 0)
                let cname: text = field(text_slice(winfo, 0, text_length(winfo)), 0)
                let wend: whole = parse_signed(field(text_slice(winfo, 0, text_length(winfo)), 1))
                let tyinfo: text = scan_type(text_slice(rest, 0, text_length(rest)), wend + 1)
                let cty: text = field(text_slice(tyinfo, 0, text_length(tyinfo)), 0)
                let tend2: whole = parse_signed(field(text_slice(tyinfo, 0, text_length(tyinfo)), 1))
                let valtext: text = text_slice(rest, tend2 + 1, text_length(rest) - (tend2 + 1))
                if cty == "text" or is_list_type(text_slice(cty, 0, text_length(cty))) or cty == "nothing" or not type_valid(text_slice(cty, 0, text_length(cty))) {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
                if not const_value_ok(text_slice(valtext, 0, text_length(valtext)), 0) {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
                // trailing ns consts register under their dotted ns.name key
                let regname: text = text_slice(cname, 0, text_length(cname))
                if const_idx >= total_consts - list_length(ns_const_recs) and list_length(ns_const_recs) > 0 {
                    let kidx: whole = const_idx - (total_consts - list_length(ns_const_recs))
                    let nsrec: text = ns_const_recs[kidx]
                    regname = field_n(text_slice(nsrec, 0, text_length(nsrec)), 0) + "." + text_slice(cname, 0, text_length(cname))
                }
                st = sym_dup_at_depth(st, text_slice(regname, 0, text_length(regname)), 0)
                if st[1] == "1" {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
                st = check_expr_text(st, text_slice(valtext, 0, text_length(valtext)), text_slice(cty, 0, text_length(cty)), 0)
                let cvt: text = st[1]
                let clit: text = st[10]
                st = compat(st, text_slice(cty, 0, text_length(cty)), text_slice(cvt, 0, text_length(cvt)), text_slice(clit, 0, text_length(clit)))
                st = sym_add(st, regname, cty, 1, 0, 0, 1)
                const_idx = const_idx + 1
            } else if tag == "FUNC" {
                let rest2: text = text_slice(core, 5, text_length(core) - 5)
                let winfo2: text = scan_word(text_slice(rest2, 0, text_length(rest2)), 0)
                let fname: text = field(text_slice(winfo2, 0, text_length(winfo2)), 0)
                let wend2: whole = parse_signed(field(text_slice(winfo2, 0, text_length(winfo2)), 1))
                let popen: whole = find_byte_from(text_slice(core, 0, text_length(core)), 5 + wend2, 40)
                let pclose: whole = find_byte_from(text_slice(core, 0, text_length(core)), popen, 41)
                let params_raw: text = text_slice(core, popen + 1, pclose - (popen + 1))
                let params_csv: text = ""
                let pp: whole = 0
                while pp < text_length(params_raw) {
                    let seg_end: whole = find_byte_from(text_slice(params_raw, 0, text_length(params_raw)), pp, 44)
                    if seg_end < 0 {
                        seg_end = text_length(params_raw)
                    }
                    let seg: text = text_slice(params_raw, pp, seg_end - pp)
                    let colon2: whole = find_byte_from(text_slice(seg, 0, text_length(seg)), 0, 58)
                    let pn2: text = text_slice(seg, 0, colon2)
                    let pt2: text = text_slice(seg, colon2 + 1, text_length(seg) - (colon2 + 1))
                    if params_csv != "" {
                        params_csv = params_csv + ","
                    }
                    params_csv = params_csv + pn2 + ":" + pt2
                    pp = seg_end + 2
                }
                let retinfo: text = scan_type(text_slice(core, 0, text_length(core)), pclose + 5)
                let fret: text = field(text_slice(retinfo, 0, text_length(retinfo)), 0)
                if is_reserved_name(text_slice(fname, 0, text_length(fname))) {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
                // trailing ns funcs register under their dotted ns.name key
                let fregname: text = text_slice(fname, 0, text_length(fname))
                if func_idx >= total_funcs - list_length(ns_func_recs) and list_length(ns_func_recs) > 0 {
                    let fkidx: whole = func_idx - (total_funcs - list_length(ns_func_recs))
                    let fnsrec: text = ns_func_recs[fkidx]
                    fregname = field_n(text_slice(fnsrec, 0, text_length(fnsrec)), 0) + "." + text_slice(fname, 0, text_length(fname))
                }
                st = func_find(st, text_slice(fregname, 0, text_length(fregname)))
                if parse_signed(st[1]) >= 0 {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
                st = func_add(st, fregname, fret, params_csv)
                func_idx = func_idx + 1
            } else if tag == "MAIN" {
                mains = mains + 1
                if mains > 1 {
                    print "ERROR " + st[12]
                    exit_with(1)
                }
            }
        }
        cur = cur + 1
        st[0] = whole_to_text(cur)
    }
    // a namespace name must not shadow a global function or struct
    let nhi: whole = 0
    while nhi < list_length(ns_names) {
        let nn: text = ns_names[nhi]
        let collision: truth = false
        st = func_find(st, text_slice(nn, 0, text_length(nn)))
        if parse_signed(st[1]) >= 0 {
            collision = true
        }
        st = sym_find(st, "struct:" + text_slice(nn, 0, text_length(nn)))
        if parse_signed(st[1]) >= 0 {
            collision = true
        }
        if collision {
            print "ERROR " + ns_lines[nhi]
            exit_with(1)
        }
        nhi = nhi + 1
    }
    if mains == 0 {
        print "ERROR 1"
        exit_with(1)
    }

    // struct validation: fields well-formed, containment acyclic
    let sidx: whole = 0
    let sstates: list of text = []
    while sidx < list_length(struct_lines) {
        list_push(sstates, "0")
        sidx = sidx + 1
    }
    sidx = 0
    while sidx < list_length(struct_lines) {
        let sentry: text = struct_lines[sidx]
        let sname3: text = field_n(text_slice(sentry, 0, text_length(sentry)), 0)
        let sline3: whole = parse_signed(field_n(text_slice(sentry, 0, text_length(sentry)), 1))
        st = sym_find(st, "struct:" + text_slice(sname3, 0, text_length(sname3)))
        let sidx9: whole = parse_signed(st[1])
        st = sym_field(st, sidx9, 1)
        let rawcsv: text = st[1]
        if rawcsv == "" {
            print "ERROR " + whole_to_text(sline3)
            exit_with(1)
        }
        let fnames3: list of text = []
        let pp9: whole = 0
        while pp9 < text_length(rawcsv) {
            let seg_end9: whole = find_byte_from(text_slice(rawcsv, 0, text_length(rawcsv)), pp9, 44)
            if seg_end9 < 0 {
                seg_end9 = text_length(rawcsv)
            }
            let seg9: text = text_slice(rawcsv, pp9, seg_end9 - pp9)
            let colon9: whole = find_byte_from(text_slice(seg9, 0, text_length(seg9)), 0, 58)
            let fn9: text = text_slice(seg9, 0, colon9)
            let ft9: text = text_slice(seg9, colon9 + 1, text_length(seg9) - (colon9 + 1))
            let dup9: truth = false
            let q9: whole = 0
            while q9 < list_length(fnames3) {
                if fnames3[q9] == fn9 {
                    dup9 = true
                }
                q9 = q9 + 1
            }
            if dup9 {
                print "ERROR " + whole_to_text(sline3)
                exit_with(1)
            }
            list_push(fnames3, fn9)
            st = type_known(st, text_slice(ft9, 0, text_length(ft9)))
            if st[1] != "1" {
                print "ERROR " + whole_to_text(sline3)
                exit_with(1)
            }
            pp9 = seg_end9 + 1
        }
        sidx = sidx + 1
    }
    let progress: whole = 1
    while progress == 1 {
        progress = 0
        let ci: whole = 0
        while ci < list_length(struct_lines) {
            if sstates[ci] == "0" {
                let centry: text = struct_lines[ci]
                let cname9: text = field_n(text_slice(centry, 0, text_length(centry)), 0)
                st = sym_find(st, "struct:" + text_slice(cname9, 0, text_length(cname9)))
                let cidx9: whole = parse_signed(st[1])
                st = sym_field(st, cidx9, 1)
                let craw: text = st[1]
                let ready: truth = true
                let pp10: whole = 0
                while pp10 < text_length(craw) {
                    let se10: whole = find_byte_from(text_slice(craw, 0, text_length(craw)), pp10, 44)
                    if se10 < 0 {
                        se10 = text_length(craw)
                    }
                    let sg10: text = text_slice(craw, pp10, se10 - pp10)
                    let co10: whole = find_byte_from(text_slice(sg10, 0, text_length(sg10)), 0, 58)
                    let ft10: text = text_slice(sg10, co10 + 1, text_length(sg10) - (co10 + 1))
                    let u10: text = text_slice(ft10, 0, text_length(ft10))
                    while is_list_type(text_slice(u10, 0, text_length(u10))) {
                        u10 = elem_type(text_slice(u10, 0, text_length(u10)))
                    }
                    let di10: whole = 0
                    while di10 < list_length(struct_lines) {
                        let dentry: text = struct_lines[di10]
                        if field_n(text_slice(dentry, 0, text_length(dentry)), 0) == u10 and sstates[di10] != "2" {
                            ready = false
                        }
                        di10 = di10 + 1
                    }
                    pp10 = se10 + 1
                }
                if ready {
                    sstates[ci] = "2"
                    progress = 1
                }
            }
            ci = ci + 1
        }
    }
    let fi10: whole = 0
    while fi10 < list_length(struct_lines) {
        if sstates[fi10] != "2" {
            let fentry: text = struct_lines[fi10]
            print "ERROR " + field_n(text_slice(fentry, 0, text_length(fentry)), 1)
            exit_with(1)
        }
        fi10 = fi10 + 1
    }

    // pass 2: check bodies
    cur = 1
    st[0] = "1"
    let func_idx2: whole = 0
    while cur < nl {
        st = line_at(st, cur)
        let line2: text = st[1]
        let handled: truth = false
        if leading_spaces(text_slice(line2, 0, text_length(line2))) == 0 {
            let core2: text = core_line(text_slice(line2, 0, text_length(line2)))
            let tag2: text = first_word(text_slice(core2, 0, text_length(core2)))
            st[12] = whole_to_text(src_line_of(text_slice(line2, 0, text_length(line2))))
            if tag2 == "FUNC" {
                handled = true
                let rest3: text = text_slice(core2, 5, text_length(core2) - 5)
                let winfo3: text = scan_word(text_slice(rest3, 0, text_length(rest3)), 0)
                let fname2: text = field(text_slice(winfo3, 0, text_length(winfo3)), 0)
                let wend3: whole = parse_signed(field(text_slice(winfo3, 0, text_length(winfo3)), 1))
                let popen2: whole = find_byte_from(text_slice(core2, 0, text_length(core2)), 5 + wend3, 40)
                let pclose2: whole = find_byte_from(text_slice(core2, 0, text_length(core2)), popen2, 41)
                let params_raw2: text = text_slice(core2, popen2 + 1, pclose2 - (popen2 + 1))
                let retinfo2: text = scan_type(text_slice(core2, 0, text_length(core2)), pclose2 + 5)
                let fret2: text = field(text_slice(retinfo2, 0, text_length(retinfo2)), 0)
                let header_line: whole = parse_signed(st[12])
                // trailing ns funcs are checked inside their namespace
                st[15] = ""
                if func_idx2 >= total_funcs - list_length(ns_func_recs) and list_length(ns_func_recs) > 0 {
                    let fkidx2: whole = func_idx2 - (total_funcs - list_length(ns_func_recs))
                    let frec: text = ns_func_recs[fkidx2]
                    st[15] = field_n(text_slice(frec, 0, text_length(frec)), 0)
                }
                func_idx2 = func_idx2 + 1
                st[2] = text_slice(fret2, 0, text_length(fret2))
                st[4] = "1"
                let pp3: whole = 0
                while pp3 < text_length(params_raw2) {
                    let seg_end2: whole = find_byte_from(text_slice(params_raw2, 0, text_length(params_raw2)), pp3, 44)
                    if seg_end2 < 0 {
                        seg_end2 = text_length(params_raw2)
                    }
                    let seg2: text = text_slice(params_raw2, pp3, seg_end2 - pp3)
                    let colon3: whole = find_byte_from(text_slice(seg2, 0, text_length(seg2)), 0, 58)
                    let pn3: text = text_slice(seg2, 0, colon3)
                    let pt3: text = text_slice(seg2, colon3 + 1, text_length(seg2) - (colon3 + 1))
                    st = type_known(st, text_slice(pt3, 0, text_length(pt3)))
                    if st[1] != "1" {
                        print "ERROR " + st[12]
                        exit_with(1)
                    }
                    st = sym_dup_at_depth(st, text_slice(pn3, 0, text_length(pn3)), 1)
                    if st[1] == "1" {
                        print "ERROR " + st[12]
                        exit_with(1)
                    }
                    st = sym_add(st, pn3, pt3, 1, 0, 1, 0)
                    pp3 = seg_end2 + 2
                }
                st[4] = "2"
                st[0] = whole_to_text(cur + 1)
                st = check_block(st, 0)
                let body_ret: text = st[1]
                st = type_known(st, text_slice(fret2, 0, text_length(fret2)))
                if fret2 != "nothing" and fret2 != "" and st[1] != "1" {
                    print "ERROR " + whole_to_text(header_line)
                    exit_with(1)
                }
                if fret2 != "nothing" and body_ret != "1" {
                    print "ERROR " + whole_to_text(header_line)
                    exit_with(1)
                }
                st = truncate_syms(st, 1)
                st[4] = "0"
                st[2] = "nothing"
                st[15] = ""
                cur = parse_int(st[0])
            } else if tag2 == "MAIN" {
                handled = true
                st[15] = ""
                st[2] = "nothing"
                st[4] = "2"
                st[0] = whole_to_text(cur + 1)
                st = check_block(st, 0)
                st = truncate_syms(st, 1)
                st[4] = "0"
                cur = parse_int(st[0])
            }
        }
        if not handled {
            cur = cur + 1
            st[0] = whole_to_text(cur)
        }
    }
    return st
}

// ---- namespace member table (stage 2.2) ----
// The records ("NSM|<ns>|<kind>|..." with kind ns|const|func) ride beyond
// the dump lines (index >= st[13]); the drivers append them from the
// parser's %%NSTABLE tail in dump order.
make function nsrec_count(st: list of text) -> list of text {
    let start: whole = 16 + parse_int(st[5]) + parse_int(st[6]) + parse_int(st[13])
    let n: whole = 0
    let i: whole = start
    while i < list_length(st) {
        if pfx(st[i], "NSM|") {
            n = n + 1
        }
        i = i + 1
    }
    st[1] = whole_to_text(n)
    return st
}

make function nsrec_at(st: list of text, i: whole) -> list of text {
    let ridx: whole = parse_int(st[13]) + i
    st = line_at(st, ridx)
    return st
}

// Is `name` a namespace imported by this program?
make function ns_is_registered(st: list of text, name: text) -> list of text {
    let total: whole = 0
    st = nsrec_count(st)
    total = parse_int(st[1])
    let i: whole = 0
    while i < total {
        st = nsrec_at(st, i)
        let rec: text = st[1]
        if field_n(text_slice(rec, 0, text_length(rec)), 2) == "ns" and field_n(text_slice(rec, 0, text_length(rec)), 1) == name {
            st[1] = "1"
            return st
        }
        i = i + 1
    }
    st[1] = "0"
    return st
}

make function split_lines(dump: text) -> list of text {
    let lines: list of text = []
    let start: whole = 0
    let j: whole = 0
    while j < text_length(dump) {
        if byte_at(dump, j) == 10 {
            list_push(lines, text_slice(dump, start, j - start))
            start = j + 1
        }
        j = j + 1
    }
    if start < text_length(dump) {
        list_push(lines, text_slice(dump, start, text_length(dump) - start))
    }
    return lines
}

make function new_checker_state(lines: list of text) -> list of text {
    let st: list of text = []
    list_push(st, "1")
    list_push(st, "0")
    list_push(st, "nothing")
    list_push(st, "0")
    list_push(st, "0")
    list_push(st, "0")
    list_push(st, "0")
    list_push(st, "0")
    list_push(st, "")
    list_push(st, "")
    list_push(st, "")
    list_push(st, "")
    list_push(st, "1")
    list_push(st, whole_to_text(list_length(lines)))
    list_push(st, "")
    list_push(st, "")
    let li: whole = 0
    while li < list_length(lines) {
        list_push(st, lines[li])
        li = li + 1
    }
    return st
}

// NOTE: no main function here by design — this file is the checker
// library imported by checker_main.bsl (tool driver) and codegen.bsl
// (stage 1b slice 4). A program gets exactly one main.

