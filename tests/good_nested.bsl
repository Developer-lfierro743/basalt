// Good program: stage-2 nested lists (depth 2). Indexing a nested list
// returns a deep copy of the sublist. Expected output:
// 2
// 5
// 3
// 2
// 7
// c

make main function {
    let grid: list of list of whole = [[1, 2], [3, 4, 5]]
    print list_length(grid)
    print grid[1][2]

    let row: list of whole = grid[0]
    list_push(row, 99)
    print list_length(row)
    print list_length(grid[0])

    grid[1] = [7]
    print grid[1][0]

    let words: list of list of text = [["a"], ["b", "c"]]
    print words[1][1]
}
