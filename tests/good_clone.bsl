// Good program: list_clone deep-copies (text elements included).
// Expected output:
// 3
// 4
// 30
// a
// z

make main function {
    let xs: list of whole = [10, 20, 30]
    print list_length(xs)

    let ys: list of whole = list_clone(xs)
    list_push(ys, 40)
    print list_length(ys)
    print ys[2]

    let ws: list of text = ["a", "b"]
    let ws2: list of text = list_clone(ws)
    ws2[0] = "z"
    print ws[0]
    print ws2[0]
}
