// test-sample.bsl — opens in VS Code to eyeball the Basalt grammar.
// Everything here is valid stage-2.1 Basalt: `basaltc test-sample.bsl` compiles it.
// Companion file: test-lib.bsl (imported below with a namespace alias).

import "test-lib.bsl" as lib

make constant LIMIT: whole = 100

make struct Point {
    x: whole
    y: whole
}

make function make_point(px: whole, py: whole) -> Point {
    return Point { x: px, y: py }
}

make function magnitude(p: Point) -> whole {
    let ax: whole = p.x
    if ax < 0 {
        ax = 0 - ax
    }
    let ay: whole = p.y
    if ay < 0 {
        ay = 0 - ay
    }
    return ax + ay
}

make main function {
    // text with \n \t \r \" \\ escapes
    let greeting: text = "Hello, \"Basalt\"!\n"
    print "len: " + whole_to_text(text_length(greeting))
    print greeting

    // numbers: whole and fraction literals, casts, operators
    let price: fraction = 1.5
    let rounded: whole = price as whole
    print "rounded: " + whole_to_text(rounded)
    print "limit/10: " + whole_to_text(LIMIT / 10)

    // struct literal + field access + namespace call
    let origin: Point = Point { x: 0, y: 0 }
    let far: Point = make_point(9, 4)
    print "far magnitude: " + whole_to_text(magnitude(far))
    print "origin: " + whole_to_text(origin.x) + ", " + whole_to_text(origin.y)
    print lib.label() + whole_to_text(lib.answer())

    // lists, nested lists, list builtins
    let xs: list of whole = [10, 20, 30]
    list_push(xs, 40)
    print "list length: " + whole_to_text(list_length(xs))
    print "second: " + whole_to_text(list_get(xs, 1))
    let copy: list of whole = list_clone(xs)
    print "clone first: " + whole_to_text(copy[0])
    let grid: list of list of whole = [xs, copy]
    print "grid[1][2]: " + whole_to_text(grid[1][2])

    // text builtins (all borrow their text arguments)
    let word: text = "basalt"
    print "byte 0: " + whole_to_text(byte_at(word, 0))
    print "as byte: " + text_of_byte(66)
    print "slice: " + text_slice(word, 0, 3)
    print word

    // truth + control flow
    let flag: truth = true and not false
    if flag or LIMIT > 50 {
        print "flag is true"
    } else if LIMIT == 100 {
        print "LIMIT is 100"
    } else {
        print "else branch"
    }

    let count: whole = 0
    while count < 3 {
        count = count + 1
        if count == 2 {
            continue
        }
        print "count: " + whole_to_text(count)
        if count == 3 {
            break
        }
    }

    // host builtins: files, args, exit (native target)
    write_file("test-sample.out", "written by test-sample.bsl\n")
    let back: text = read_file("test-sample.out")
    print "read back " + whole_to_text(text_length(back)) + " bytes"
    if arg_count() > 1 {
        print "first arg: " + arg_at(1)
    }

    print "done"
    exit_with(0)
}
