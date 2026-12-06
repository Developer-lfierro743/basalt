// Module fixture: imported as `Math` by good_modules.bsl.
make constant LIMIT: whole = 10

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
