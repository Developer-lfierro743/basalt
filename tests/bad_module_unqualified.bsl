// Expected error: aliased module declarations are not merged into the
// global namespace; unqualified use must fail.

import "lib_point.bsl" as geo

make main function {
    print make_point(1, 2).x
}
