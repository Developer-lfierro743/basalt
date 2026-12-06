// Good program: stage-2.2 namespaced module import. The imported file's
// functions and structs are reachable ONLY through the namespace `m`
// (m.add(...), m.Point as a type, m.Point { ... } literals); field access
// on namespaced struct values works unchanged. Constants are not exposed
// through a namespace in stage 2.2.
// Expected output:
// 42
// 0
// 7

import "lib_ns.bsl" as m

make main function {
    print m.add(20, 22)
    let p: m.Point = m.origin()
    print p.x + p.y
    let q: m.Point = m.Point { x: 3, y: 4 }
    print q.x + q.y
}
