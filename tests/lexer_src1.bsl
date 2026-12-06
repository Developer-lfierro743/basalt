// lexer parity source 1 (input only; tokenized by both lexers in make test)
make constant LIMIT: whole = 100

make function add(a: whole, b: whole) -> whole {
    return a + b
}

make main function {
    let msg: text = "hi \"there\" = ok"
    let xs: list of whole = [1, 25, 300]
    xs[0] = 7
    if LIMIT >= 100 and not false {
        print msg
    }
}
