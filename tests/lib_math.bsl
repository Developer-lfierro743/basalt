// Library imported by good_import.bsl. Stage-0 imports merge the
// imported file's declarations into the importing program.

make function square(x: whole) -> whole {
    return x * x
}

make constant LIB_TAG: whole = 42
