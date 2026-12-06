// parser_main.bsl - command-line driver for the Basalt parser (stage 1b).
// Imports the parser library (which imports the lexer library).

import "parser.bsl"

make main function {
    if arg_count() != 2 {
        print "usage: bsl_parser <file.bsl>"
        exit_with(2)
    }
    let path: text = arg_at(1)
    let src: text = read_file(path)
    let toks: list of text = expand_imports(tokenize(src), dir_of(path), "", 0, 0)
    let st: list of text = []
    list_push(st, "0")
    list_push(st, "")
    let i: whole = 0
    while i < list_length(toks) {
        list_push(st, toks[i])
        i = i + 1
    }
    st = parse_program(st)
    print st[1]
}
