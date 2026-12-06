// lexer_main.bsl - command-line driver for the Basalt lexer (stage 1b).
// Imports the lexer library (tokenize) and provides the single main.

import "lexer.bsl"

make main function {
    if arg_count() != 2 {
        print "usage: bsl_lexer <file.bsl>"
        exit_with(2)
    }
    let path: text = arg_at(1)
    let src: text = read_file(path)
    let toks: list of text = tokenize(src)
    let i: whole = 0
    while i < list_length(toks) {
        print toks[i]
        i = i + 1
    }
}
