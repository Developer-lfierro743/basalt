// Expected error: Math has no declaration 'nope'.

import "mod_math.bsl" as Math

make main function {
    print Math.nope(1)
}
