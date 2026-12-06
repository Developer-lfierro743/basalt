// Expected error: missing entry point.
// A Basalt program needs exactly one 'make main function'.

make function not_main(x: whole) -> whole {
    return x
}
