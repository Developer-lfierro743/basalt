// Expected error: duplicate module alias 'Math' — the same namespace name
// may be used for only one import per program.

import "mod_math.bsl" as Math
import "lib_math.bsl" as Math

make main function {
    print Math.add(1, 2)
}
