// lexer.bsl - stage 1b slice 1: the Basalt lexer, written in Basalt.
//
// Compiled by the stage-0/1a C bootstrap (basaltc), this program reads a
// .bsl source file and prints its tokens, one per line, in the encoding:
//
//     kind|line|col|lexeme
//
// kind codes match the C lexer's TK_* enumeration exactly (see
// src/basaltc.c), so `make test` can diff this program's output against
// the C compiler's `--tokens` oracle on the same input. That parity is
// the stage-1b lexer exit criterion; the parser is the next slice.
//
// Limitations of this slice (by design, documented honestly):
// - Errors print to stdout (Basalt has no stderr builtin yet) and exit
//   with a nonzero status via exit_with.
// - An unexpected character is fatal here; the C lexer reports and
//   recovers. Error recovery parity comes with the parser slice.

make function is_alpha(b: whole) -> truth {
    return (b >= 65 and b <= 90) or (b >= 97 and b <= 122) or b == 95
}

make function is_digit(b: whole) -> truth {
    return b >= 48 and b <= 57
}

make function is_alnum(b: whole) -> truth {
    return is_alpha(b) or is_digit(b)
}

// Token kind codes identical to the C compiler's TK_* enum order.
make function keyword_code(word: text) -> whole {
    if word == "make" {
        return 5
    } else if word == "function" {
        return 6
    } else if word == "main" {
        return 7
    } else if word == "constant" {
        return 8
    } else if word == "let" {
        return 9
    } else if word == "if" {
        return 10
    } else if word == "else" {
        return 11
    } else if word == "while" {
        return 12
    } else if word == "return" {
        return 13
    } else if word == "print" {
        return 14
    } else if word == "break" {
        return 15
    } else if word == "continue" {
        return 16
    } else if word == "import" {
        return 17
    } else if word == "and" {
        return 18
    } else if word == "or" {
        return 19
    } else if word == "not" {
        return 20
    } else if word == "as" {
        return 21
    } else if word == "true" {
        return 22
    } else if word == "false" {
        return 23
    } else if word == "list" {
        return 24
    } else if word == "of" {
        return 25
    } else if word == "struct" {
        return 48
    }
    return 1
}

// One token encoded as kind|line|col|lexeme. kind/line/col are numeric
// (never contain '|'), so splitting on the first three '|' recovers the
// lexeme even when a text literal itself contains '|'.
make function make_token(kind: whole, line: whole, col: whole, lexeme: text) -> text {
    return whole_to_text(kind) + "|" + whole_to_text(line) + "|" + whole_to_text(col) + "|" + lexeme
}

make function tokenize(src: text) -> list of text {
    let toks: list of text = []
    let n: whole = text_length(src)
    let pos: whole = 0
    let line: whole = 1
    let col: whole = 1

    while pos < n {
        let c: whole = byte_at(src, pos)

        if c == 32 or c == 9 or c == 13 {
            pos = pos + 1
            col = col + 1
            continue
        }
        if c == 10 {
            pos = pos + 1
            line = line + 1
            col = 1
            continue
        }
        if c == 47 and pos + 1 < n and byte_at(src, pos + 1) == 47 {
            while pos < n and byte_at(src, pos) != 10 {
                pos = pos + 1
                col = col + 1
            }
            continue
        }

        let tok_line: whole = line
        let tok_col: whole = col
        let start: whole = pos

        if is_alpha(c) {
            while pos < n and is_alnum(byte_at(src, pos)) {
                pos = pos + 1
                col = col + 1
            }
            let word: text = text_slice(src, start, pos - start)
            let kind: whole = keyword_code(text_slice(word, 0, text_length(word)))
            list_push(toks, make_token(kind, tok_line, tok_col, word))
        } else if is_digit(c) {
            while pos < n and is_digit(byte_at(src, pos)) {
                pos = pos + 1
                col = col + 1
            }
            let kind: whole = 2
            if pos < n and byte_at(src, pos) == 46 and pos + 1 < n and is_digit(byte_at(src, pos + 1)) {
                kind = 3
                pos = pos + 1
                col = col + 1
                while pos < n and is_digit(byte_at(src, pos)) {
                    pos = pos + 1
                    col = col + 1
                }
            }
            list_push(toks, make_token(kind, tok_line, tok_col, text_slice(src, start, pos - start)))
        } else if c == 34 {
            pos = pos + 1
            col = col + 1
            let decoded: text = ""
            let closed: truth = false
            while pos < n {
                let ch: whole = byte_at(src, pos)
                if ch == 34 {
                    pos = pos + 1
                    col = col + 1
                    closed = true
                    break
                }
                if ch == 10 {
                    break
                }
                if ch == 92 and pos + 1 < n {
                    let e: whole = byte_at(src, pos + 1)
                    pos = pos + 2
                    col = col + 2
                    let out: whole = e
                    if e == 110 {
                        out = 10
                    } else if e == 116 {
                        out = 9
                    } else if e == 114 {
                        out = 13
                    } else if e == 92 {
                        out = 92
                    } else if e == 34 {
                        out = 34
                    }
                    decoded = decoded + text_of_byte(out)
                } else {
                    decoded = decoded + text_of_byte(ch)
                    pos = pos + 1
                    col = col + 1
                }
            }
            if not closed {
                print "error: unterminated text literal"
                exit_with(1)
            }
            list_push(toks, make_token(4, tok_line, tok_col, decoded))
        } else {
            let kind: whole = 0
            let adv: whole = 1
            let lexeme: text = ""
            let has_next: truth = pos + 1 < n
            let nb: whole = 0
            if has_next {
                nb = byte_at(src, pos + 1)
            }
            if c == 40 {
                kind = 26
                lexeme = "("
            } else if c == 41 {
                kind = 27
                lexeme = ")"
            } else if c == 123 {
                kind = 28
                lexeme = "{"
            } else if c == 125 {
                kind = 29
                lexeme = "}"
            } else if c == 91 {
                kind = 30
                lexeme = "["
            } else if c == 93 {
                kind = 31
                lexeme = "]"
            } else if c == 44 {
                kind = 32
                lexeme = ","
            } else if c == 46 {
                kind = 49
                lexeme = "."
            } else if c == 58 {
                kind = 33
                lexeme = ":"
            } else if c == 59 {
                kind = 34
                lexeme = ";"
            } else if c == 43 {
                kind = 42
                lexeme = "+"
            } else if c == 42 {
                kind = 44
                lexeme = "*"
            } else if c == 47 {
                kind = 45
                lexeme = "/"
            } else if c == 37 {
                kind = 46
                lexeme = "%"
            } else if c == 61 {
                if has_next and nb == 61 {
                    kind = 36
                    lexeme = "=="
                    adv = 2
                } else {
                    kind = 35
                    lexeme = "="
                }
            } else if c == 33 {
                if has_next and nb == 61 {
                    kind = 37
                    lexeme = "!="
                    adv = 2
                } else {
                    kind = 20
                    lexeme = "not"
                }
            } else if c == 60 {
                if has_next and nb == 61 {
                    kind = 39
                    lexeme = "<="
                    adv = 2
                } else {
                    kind = 38
                    lexeme = "<"
                }
            } else if c == 62 {
                if has_next and nb == 61 {
                    kind = 41
                    lexeme = ">="
                    adv = 2
                } else {
                    kind = 40
                    lexeme = ">"
                }
            } else if c == 45 {
                if has_next and nb == 62 {
                    kind = 47
                    lexeme = "->"
                    adv = 2
                } else {
                    kind = 43
                    lexeme = "-"
                }
            } else {
                print "error: unexpected character"
                exit_with(1)
            }
            pos = pos + adv
            col = col + adv
            list_push(toks, make_token(kind, tok_line, tok_col, lexeme))
        }
    }

    list_push(toks, make_token(0, line, col, ""))
    return toks
}

// NOTE: no main function here by design — this file is the lexer library
// imported by lexer_main.bsl (tool driver) and by parser.bsl (stage 1b
// slice 2). A program gets exactly one main; importers provide it.
