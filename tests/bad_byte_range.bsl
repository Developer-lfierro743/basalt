// Expected error: 700 does not fit in a byte (0..255), and Basalt has
// no implicit narrowing for variables - only fitting literals pass.

make main function {
    let b: byte = 700
    print b
}
