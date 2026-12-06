// Expected error: wrong argument count.
// triple takes 1 argument; the call passes 2.

make function triple(x: whole) -> whole {
    return x * 3
}

make main function {
    print triple(1, 2)
}
