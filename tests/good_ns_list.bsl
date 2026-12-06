// Good program: lists of namespaced structs (stage-2.2 regression — the
// C backend must emit BasaltListm_P, never BasaltListm.P).
// Expected output:
// 5
// 9

import "lib_ns.bsl" as m

make main function {
    let pts: list of m.Point = [m.Point { x: 2, y: 3 }, m.Point { x: 4, y: 5 }]
    print pts[0].x + pts[0].y
    print pts[1].x + pts[1].y
}
