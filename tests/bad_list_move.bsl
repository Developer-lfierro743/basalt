// Expected error: passing nums to sum_list MOVES the list, so using it
// afterwards must fail compilation.

make function sum_list(xs: list of whole) -> whole {
    return list_length(xs)
}

make main function {
    let nums: list of whole = [1, 2, 3]
    print sum_list(nums)
    print list_length(nums)
}
