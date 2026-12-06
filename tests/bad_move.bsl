// Expected error: use-after-move.
// msg (text) is moved into length_of by the call below, so printing it
// afterwards must fail compilation. Fix: assign msg a new text value
// after the call before using it again.

make function length_of(s: text) -> whole {
    return text_length(s)
}

make main function {
    let msg: text = "hello"
    let n: whole = length_of(msg)
    print msg
    print n
}
