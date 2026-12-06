// Expected error: s is moved inside the if branch (concat consumes it),
// so after the if it is may-be-moved = dead. Using it must fail.

make main function {
    let s: text = "hi"
    if true {
        print s + "!"
    }
    print s
}
