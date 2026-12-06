// codegen_main.bsl - command-line driver for the Basalt code generator
// (stage 1b slice 4). Imports the codegen library (which imports the
// checker, parser, and lexer libraries): lex -> parse -> check ->
// emit C11 (native or, with --wasm, no-libc C for clang wasm32).
//
// Usage: bsl_codegen [--wasm] <file.bsl> -o <out.c>
// (On invalid input the checker prints "ERROR <line>" and exits 1;
// usage errors exit 2. Diagnostics go to stdout — Basalt has no
// stderr builtin yet.)

import "codegen.bsl"

make main function {
    let wasm_flag: whole = 0
    let input: text = ""
    let output: text = ""
    let i: whole = 1
    while i < arg_count() {
        let a: text = arg_at(i)
        if a == "--wasm" {
            wasm_flag = 1
        } else if a == "-o" {
            i = i + 1
            if i >= arg_count() {
                print "usage: bsl_codegen [--wasm] <file.bsl> -o <out.c>"
                exit_with(2)
            }
            output = arg_at(i)
        } else if input == "" {
            input = a
        } else {
            print "usage: bsl_codegen [--wasm] <file.bsl> -o <out.c>"
            exit_with(2)
        }
        i = i + 1
    }
    if input == "" {
        print "usage: bsl_codegen [--wasm] <file.bsl> -o <out.c>"
        exit_with(2)
    }
    if output == "" {
        output = text_slice(input, 0, text_length(input)) + ".c"
    }
    let src: text = read_file(input)
    let toks: list of text = expand_imports(tokenize(src), dir_of(input), "", 0, 0)
    let pst: list of text = []
    list_push(pst, "0")
    list_push(pst, "")
    let j: whole = 0
    while j < list_length(toks) {
        list_push(pst, toks[j])
        j = j + 1
    }
    pst = parse_program(pst)
    let dump: text = pst[1]
    let st: list of text = new_checker_state(split_lines(dump))
    // stage 2.2: copy the namespace member table (the parser leaves it in
    // its state after the "%%NSTABLE" marker) beyond the dump lines
    let tbl: whole = -1
    let ti: whole = 0
    while ti < list_length(pst) {
        if pst[ti] == "%%NSTABLE" {
            tbl = ti
        }
        ti = ti + 1
    }
    if tbl >= 0 {
        let tj: whole = tbl + 1
        while tj < list_length(pst) {
            list_push(st, pst[tj])
            tj = tj + 1
        }
    }
    st = check_program(st)
    st[3] = whole_to_text(wasm_flag)
    st[12] = "0"
    st[0] = "1"
    st = codegen_program(st)
    // the emitted C starts after the dump lines AND the NSM table entries
    let nsm_count: whole = 0
    let qi: whole = 0
    while qi < list_length(st) {
        if pfx(st[qi], "NSM|") {
            nsm_count = nsm_count + 1
        }
        qi = qi + 1
    }
    let start: whole = 16 + parse_int(st[5]) + parse_int(st[6]) + parse_int(st[13]) + nsm_count
    let out: text = ""
    let k: whole = start
    while k < list_length(st) {
        out = out + st[k] + "\n"
        k = k + 1
    }
    write_file(output, out)
}
