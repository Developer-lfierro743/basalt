// Expected error: Point has no field 'z'.

make struct Point {
    x: whole
    y: whole
}

make main function {
    let p: Point = Point { x: 1, y: 2 }
    print p.z
}
