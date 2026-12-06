// checker_main.bsl - command-line driver for the Basalt checker (stage 1b).
// Imports the checker library (which imports parser and lexer libraries).

import "checker.bsl"

make main function {
    if arg_count() != 2 {
        print "usage: bsl_checker <file.bsl>"
        exit_with(2)
    }
    let path: text = arg_at(1)
    let src: text = read_file(path)
    let toks: list of text = expand_imports(tokenize(src), dir_of(path), "", 0, 0)
    let pst: list of text = []
    list_push(pst, "0")
    list_push(pst, "")
    let i: whole = 0
    while i < list_length(toks) {
        list_push(pst, toks[i])
        i = i + 1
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
    print "OK"
}
