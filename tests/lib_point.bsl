// Module fixture: imported as `geo` by bad_module_unqualified.bsl, which
// then calls make_point unqualified — that must fail, because aliased
// (namespaced) declarations are NOT merged into the global namespace.

make struct Point {
    x: whole
    y: whole
}

make function make_point(x: whole, y: whole) -> Point {
    return Point { x: x, y: y }
}
