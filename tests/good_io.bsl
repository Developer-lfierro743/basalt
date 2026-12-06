// Good program: stage-1a text/host builtins. Run from the repo root
// (write_file uses the relative path build/io_test_out.txt).
// Expected output:
// 66
// 33
// Basalt
// ?
// file-content-42
// 1

make main function {
    let s: text = "Basalt!"
    print byte_at(s, 0)
    print byte_at(s, 6)
    print text_slice(s, 0, 6)
    print text_of_byte(63)

    write_file("build/io_test_out.txt", "file-content-42")
    let back: text = read_file("build/io_test_out.txt")
    print back

    print arg_count()
}
