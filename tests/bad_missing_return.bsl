// Expected error: missing return on one path.
// The else path can reach the end of half() without returning.

make function half(x: whole) -> whole {
    if x > 10 {
        return 1
    } else {
        let y: whole = x + 1
    }
}

make main function {
    print half(3)
}
