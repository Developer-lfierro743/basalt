// Good program: stage-1a lists. Expected output:
// 3
// 20
// 95
// 2
// alpha!
// gamma
// 0
// 10

make function sum_list(xs: list of whole) -> whole {
    let total: whole = 0
    let i: whole = 0
    while i < list_length(xs) {
        total = total + xs[i]
        i = i + 1
    }
    return total
}

make function make_words() -> list of text {
    let ws: list of text = []
    list_push(ws, "alpha")
    list_push(ws, "beta")
    return ws
}

make main function {
    let nums: list of whole = [10, 20, 30]
    print list_length(nums)
    print nums[1]

    list_push(nums, 40)
    nums[0] = 5

    let total: whole = 0
    let i: whole = 0
    while i < list_length(nums) {
        total = total + nums[i]
        i = i + 1
    }
    print total

    let words: list of text = make_words()
    print list_length(words)
    print words[0] + "!"
    words[1] = "gamma"
    print words[1]

    let empty: list of whole = []
    print list_length(empty)

    print sum_list([1, 2, 3, 4])
}
