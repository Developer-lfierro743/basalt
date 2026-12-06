// Expected error: namespace 'm' has no function 'nope' (unknown member of a
// namespaced import is a compile error with file:line:col).
import "lib_ns.bsl" as m

make main function {
    print m.nope(1)
}
