// Expected error: "x" is text; it cannot go into a list of whole.

make main function {
    let xs: list of whole = [1, "x"]
    print list_length(xs)
}
