// Fixture: second file bound to the same namespace by bad_ns_dup.bsl. Its
// add() collides with lib_ns.bsl's add() under the shared alias, so both
// compilers reject the program.
make function add(a: whole, b: whole) -> whole {
    return a - b
}
