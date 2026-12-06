// Good program: import merges lib_math.bsl.
// Expected output:
// 25 and 42

import "lib_math.bsl"

make main function {
    let r: whole = square(5)
    print whole_to_text(r) + " and " + whole_to_text(LIB_TAG)
}
