// test-lib.bsl — companion module for test-sample.bsl (imported as `lib`).
make constant ANSWER: whole = 42

make function label() -> text {
    return "[lib] "
}

make function answer() -> whole {
    return ANSWER
}
