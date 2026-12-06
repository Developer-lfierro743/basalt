// Library imported with a namespace (`as m`) by good_modules.bsl. Its
// declarations are reachable only as m.add / m.Point from the importer.
make struct Point {
    x: whole
    y: whole
}

make function add(a: whole, b: whole) -> whole {
    return a + b
}

make function origin() -> Point {
    return Point { x: 0, y: 0 }
}
