// hello.bsl - a first Basalt program (frozen stage-0 syntax only)
// Build: basaltc examples/hello.bsl -o build/hello.c

make function greet(name: text) -> text {
    return "Hello, " + name + "!"
}

make function add(a: whole, b: whole) -> whole {
    return a + b
}

make main function {
    let greeting: text = greet("Basalt")
    print greeting

    let total: whole = add(2, 3)
    total = total * 4
    print "total: " + whole_to_text(total)

    let answer: whole
    answer = add(total, 2)
    print "answer: " + whole_to_text(answer)

    let price: fraction = 1.5
    let doubled: fraction = price * 2.0
    print "doubled price: " + fraction_to_text(doubled)

    if total >= 20 {
        print "total is at least 20"
    } else {
        print "total is below 20"
    }

    // text moves on pass: word is consumed by text_length below,
    // so it must not be used after this line
    let word: text = "Basalt"
    let word_len: whole = text_length(word)
    print "word length: " + whole_to_text(word_len)

    let count: whole = 1
    while count <= 3 {
        print count
        count = count + 1
    }
}
