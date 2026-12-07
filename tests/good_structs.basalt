// Good program: stage-2.1 structs. Expected output:
// 3
// 4
// 99
// moved!
// 4
// 2
// 7

make struct Point {
    x: whole
    y: whole
}

make struct Label {
    text: text
    pos: Point
}

make function make_point(px: whole, py: whole) -> Point {
    return Point { x: px, y: py }
}

make main function {
    let p: Point = Point { x: 3, y: 4 }
    print p.x
    print p.y

    let q: Point = make_point(9, 9)
    q.x = 99
    print q.x

    let lab: Label = Label { text: "moved!", pos: p }
    print lab.text
    print lab.pos.y

    let pts: list of Point = [Point { x: 1, y: 2 }, Point { x: 5, y: 6 }]
    print list_length(pts)
    let first: Point = pts[0]
    print first.x + pts[1].y
}
