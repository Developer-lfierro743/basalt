// Expected error: duplicate namespace name 'm' — each namespace name may be
// used by only one import per program.
import "lib_ns.bsl" as m
import "lib_dup.bsl" as m

make main function {
    print m.add(1, 2)
}
