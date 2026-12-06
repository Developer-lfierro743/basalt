// Expected error: struct literal is missing field 'y'.

make struct Point {
    x: whole
    y: whole
}

make main function {
    let p: Point = Point { x: 1 }
    print p.x
}
