# Basalt stage-0 bootstrap build.
# basaltc is written in C because Basalt cannot compile itself yet
# (chicken-and-egg). Stage 1 rewrites basaltc in Basalt; see docs/ROADMAP.md.
CC      ?= cc
CFLAGS  ?= -O2 -std=c11 -Wall -Wextra

BUILD := build

all: $(BUILD)/basaltc

$(BUILD)/basaltc: src/basaltc.c | $(BUILD)
	$(CC) $(CFLAGS) -o $@ $< -lm

$(BUILD):
	mkdir -p $(BUILD)

# Compile a .basalt file to C11:  make emit SRC=examples/hello.basalt OUT=build/hello.c
emit: $(BUILD)/basaltc
	./$(BUILD)/basaltc $(SRC) -o $(OUT)

# WASM Phase A (plain wasm32 MVP via clang from generated C; see
# docs/wasm-gc-plan.md). basaltc --wasm emits a no-libc C runtime whose only
# host imports are basalt.print_*; allocation is a bump arena and free() is a
# no-op inside the instance. Runs the result under Node:
wasm: $(BUILD)/basaltc
	./$(BUILD)/basaltc --wasm examples/hello.basalt -o $(BUILD)/hello_wasm.c
	clang --target=wasm32 -nostdlib -Os -msign-ext -Wl,--no-entry -Wl,--export=__main_argc_argv -Wl,--export-memory -o $(BUILD)/hello.wasm $(BUILD)/hello_wasm.c
	node tools/run-wasm.js $(BUILD)/hello.wasm
	./$(BUILD)/basaltc --wasm examples/game_loop.basalt -o $(BUILD)/game_loop_wasm.c
	clang --target=wasm32 -nostdlib -Os -msign-ext -Wl,--no-entry -Wl,--export=__main_argc_argv -Wl,--export-memory -o $(BUILD)/game_loop.wasm $(BUILD)/game_loop_wasm.c
	node tools/run-wasm.js $(BUILD)/game_loop.wasm
	./$(BUILD)/basaltc --wasm tests/good_lists.basalt -o $(BUILD)/good_lists_wasm.c
	clang --target=wasm32 -nostdlib -Os -msign-ext -Wl,--no-entry -Wl,--export=__main_argc_argv -Wl,--export-memory -o $(BUILD)/good_lists.wasm $(BUILD)/good_lists_wasm.c
	node tools/run-wasm.js $(BUILD)/good_lists.wasm | diff - $(BUILD)/good_lists.expected && echo WASM_LISTS_OK
	./$(BUILD)/basaltc src/bsl/codegen_main.basalt -o $(BUILD)/bsl_codegen.c
	$(CC) -O2 -std=c11 -o $(BUILD)/bsl_codegen $(BUILD)/bsl_codegen.c -lm
	./$(BUILD)/bsl_codegen --wasm tests/good_lists.basalt -o $(BUILD)/good_lists_bsl_wasm.c
	clang --target=wasm32 -nostdlib -Os -msign-ext -Wl,--no-entry -Wl,--export=__main_argc_argv -Wl,--export-memory -o $(BUILD)/good_lists_bsl.wasm $(BUILD)/good_lists_bsl_wasm.c
	node tools/run-wasm.js $(BUILD)/good_lists_bsl.wasm | diff - $(BUILD)/good_lists.expected && echo WASM_CODEGEN_LISTS_OK
	./$(BUILD)/basaltc --wasm tests/good_nested.basalt -o $(BUILD)/good_nested_wasm.c
	clang --target=wasm32 -nostdlib -Os -msign-ext -Wl,--no-entry -Wl,--export=__main_argc_argv -Wl,--export-memory -o $(BUILD)/good_nested.wasm $(BUILD)/good_nested_wasm.c
	printf '2\n5\n3\n2\n7\nc\n' > $(BUILD)/good_nested.expected
	node tools/run-wasm.js $(BUILD)/good_nested.wasm | diff - $(BUILD)/good_nested.expected && echo WASM_NESTED_OK
	./$(BUILD)/basaltc --wasm tests/good_structs.basalt -o $(BUILD)/good_structs_wasm.c
	clang --target=wasm32 -nostdlib -Os -msign-ext -Wl,--no-entry -Wl,--export=__main_argc_argv -Wl,--export-memory -o $(BUILD)/good_structs.wasm $(BUILD)/good_structs_wasm.c
	printf '3\n4\n99\nmoved!\n4\n2\n7\n' > $(BUILD)/good_structs.expected
	node tools/run-wasm.js $(BUILD)/good_structs.wasm | diff - $(BUILD)/good_structs.expected && echo WASM_STRUCTS_OK

# WASM-GC Phase B gate 2 (docs/wasm-gc-plan.md §3.5 step 2): basaltc --wasmgc
# emits WAT directly (no C in between); tools/bin/wasm-tools — a pinned,
# prebuilt Bytecode Alliance binary fetched by tools/fetch-wasm-tools.sh (no
# cargo/npm on this box) — assembles it with `wasm-tools parse`; node
# tools/run-wasm.js runs it. The self-hosted codegen (src/bsl) must emit
# byte-identical WAT (parity). Expected output is the "// <line>" block under
# the "Expected output:" header in tests/good_wasmgc.basalt (that file and the
# two --wasmgc emitters belong to the C and Basalt workers).
WASMTOOLS := tools/bin/wasm-tools

wasm-gc: $(BUILD)/basaltc
	@tools/fetch-wasm-tools.sh
	./$(BUILD)/basaltc --wasmgc tests/good_wasmgc.basalt -o $(BUILD)/good_wasmgc_c.wat
	$(WASMTOOLS) parse $(BUILD)/good_wasmgc_c.wat -o $(BUILD)/good_wasmgc_c.wasm
	sed -n '/Expected output:/,$$p' tests/good_wasmgc.basalt | sed -n -e '1d' -e '/^\/\//{s/^\/\/ \{0,1\}//p' -e 'b' -e '}' -e 'q' > $(BUILD)/good_wasmgc.expected
	@if [ ! -s $(BUILD)/good_wasmgc.expected ]; then echo "wasm-gc: no expected output: tests/good_wasmgc.basalt lacks an 'Expected output:' comment block (// lines after the header)"; exit 1; fi
	node tools/run-wasm.js $(BUILD)/good_wasmgc_c.wasm | diff - $(BUILD)/good_wasmgc.expected && echo WASMGC_C_OK
	./$(BUILD)/basaltc src/bsl/codegen_main.basalt -o $(BUILD)/bsl_codegen.c
	$(CC) -O2 -std=c11 -o $(BUILD)/bsl_codegen $(BUILD)/bsl_codegen.c -lm
	./$(BUILD)/bsl_codegen tests/good_wasmgc.basalt --wasmgc -o $(BUILD)/good_wasmgc_b.wat
	diff $(BUILD)/good_wasmgc_c.wat $(BUILD)/good_wasmgc_b.wat && echo WASMGC_PARITY_OK
	$(WASMTOOLS) parse $(BUILD)/good_wasmgc_b.wat -o $(BUILD)/good_wasmgc_b.wasm
	node tools/run-wasm.js $(BUILD)/good_wasmgc_b.wasm | diff - $(BUILD)/good_wasmgc.expected && echo WASMGC_BSL_OK

test: $(BUILD)/basaltc
	./$(BUILD)/basaltc examples/hello.basalt -o $(BUILD)/hello.c
	$(CC) -O2 -std=c11 -Wall -Wextra -o $(BUILD)/hello $(BUILD)/hello.c -lm
	./$(BUILD)/hello
	./$(BUILD)/basaltc examples/game_loop.basalt -o $(BUILD)/game_loop.c
	$(CC) -O2 -std=c11 -Wall -Wextra -o $(BUILD)/game_loop $(BUILD)/game_loop.c -lm
	./$(BUILD)/game_loop
	@echo "--- bad programs must FAIL:"
	@for f in tests/bad_*.basalt; do \
		if ./$(BUILD)/basaltc $$f -o $(BUILD)/bad.c 2>/dev/null; then echo "UNEXPECTED PASS: $$f"; exit 1; \
		else echo "correctly rejected: $$f"; fi; \
	done
	@echo "--- extra good programs must produce expected output:"
	./$(BUILD)/basaltc tests/good_casts.basalt -o $(BUILD)/good_casts.c
	$(CC) -O2 -std=c11 -o $(BUILD)/good_casts $(BUILD)/good_casts.c -lm
	./$(BUILD)/good_casts > $(BUILD)/good_casts.out
	printf '2\n200\n1\nstopped at 3\nsmall ok\n' | diff - $(BUILD)/good_casts.out
	./$(BUILD)/basaltc tests/good_import.basalt -o $(BUILD)/good_import.c
	$(CC) -O2 -std=c11 -o $(BUILD)/good_import $(BUILD)/good_import.c -lm
	./$(BUILD)/good_import > $(BUILD)/good_import.out
	printf '25 and 42\n' | diff - $(BUILD)/good_import.out
	./$(BUILD)/basaltc tests/good_lists.basalt -o $(BUILD)/good_lists.c
	$(CC) -O2 -std=c11 -o $(BUILD)/good_lists $(BUILD)/good_lists.c -lm
	./$(BUILD)/good_lists > $(BUILD)/good_lists.out
	printf '3\n20\n95\n2\nalpha!\ngamma\n0\n10\n' | diff - $(BUILD)/good_lists.out
	cp $(BUILD)/good_lists.out $(BUILD)/good_lists.expected
	./$(BUILD)/basaltc tests/good_io.basalt -o $(BUILD)/good_io.c
	$(CC) -O2 -std=c11 -o $(BUILD)/good_io $(BUILD)/good_io.c -lm
	./$(BUILD)/good_io > $(BUILD)/good_io.out
	printf '66\n33\nBasalt\n?\nfile-content-42\n1\n' | diff - $(BUILD)/good_io.out
	./$(BUILD)/basaltc tests/good_clone.basalt -o $(BUILD)/good_clone.c
	$(CC) -O2 -std=c11 -o $(BUILD)/good_clone $(BUILD)/good_clone.c -lm
	./$(BUILD)/good_clone > $(BUILD)/good_clone.out
	printf '3\n4\n30\na\nz\n' | diff - $(BUILD)/good_clone.out
	./$(BUILD)/basaltc tests/good_cond_reassign.basalt -o $(BUILD)/good_cond_reassign.c
	$(CC) -O2 -std=c11 -o $(BUILD)/good_cond_reassign $(BUILD)/good_cond_reassign.c -lm
	./$(BUILD)/good_cond_reassign > $(BUILD)/good_cond_reassign.out
	printf 'hi!\nagain\n' | diff - $(BUILD)/good_cond_reassign.out
	./$(BUILD)/basaltc tests/good_modules.basalt -o $(BUILD)/good_modules.c
	$(CC) -O2 -std=c11 -o $(BUILD)/good_modules $(BUILD)/good_modules.c -lm
	./$(BUILD)/good_modules > $(BUILD)/good_modules.out
	printf '42\n0\n7\n' | diff - $(BUILD)/good_modules.out
	./$(BUILD)/basaltc tests/good_ns_list.basalt -o $(BUILD)/good_ns_list.c
	$(CC) -O2 -std=c11 -o $(BUILD)/good_ns_list $(BUILD)/good_ns_list.c -lm
	./$(BUILD)/good_ns_list > $(BUILD)/good_ns_list.out
	printf '5\n9\n' | diff - $(BUILD)/good_ns_list.out
	@echo "--- stage 1b lexer parity (Basalt lexer vs C --tokens oracle):"
	./$(BUILD)/basaltc src/bsl/lexer_main.basalt -o $(BUILD)/bsl_lexer.c
	$(CC) -O2 -std=c11 -o $(BUILD)/bsl_lexer $(BUILD)/bsl_lexer.c -lm
	@for src in tests/lexer_src1.basalt tests/lexer_src2.basalt; do \
		./$(BUILD)/basaltc --tokens $$src > $(BUILD)/lexer_c.out; \
		./$(BUILD)/bsl_lexer $$src > $(BUILD)/lexer_bsl.out; \
		diff $(BUILD)/lexer_c.out $(BUILD)/lexer_bsl.out || exit 1; \
		echo "lexer parity OK: $$src"; \
	done
	@echo "--- stage 1b parser parity (Basalt parser vs C --ast oracle):"
	./$(BUILD)/basaltc src/bsl/parser_main.basalt -o $(BUILD)/bsl_parser.c
	$(CC) -O2 -std=c11 -o $(BUILD)/bsl_parser $(BUILD)/bsl_parser.c -lm
	@for src in tests/lexer_src1.basalt tests/lexer_src2.basalt examples/hello.basalt examples/game_loop.basalt tests/good_lists.basalt tests/good_import.basalt tests/good_nested.basalt tests/good_structs.basalt; do \
		./$(BUILD)/basaltc --ast $$src > $(BUILD)/ast_c.out || exit 1; \
		./$(BUILD)/bsl_parser $$src > $(BUILD)/ast_bsl.out || exit 1; \
		diff $(BUILD)/ast_c.out $(BUILD)/ast_bsl.out || exit 1; \
		echo "parser parity OK: $$src"; \
	done
	@echo "--- stage 1b checker parity (Basalt checker vs C --check oracle):"
	./$(BUILD)/basaltc src/bsl/checker_main.basalt -o $(BUILD)/bsl_checker.c
	$(CC) -O2 -std=c11 -o $(BUILD)/bsl_checker $(BUILD)/bsl_checker.c -lm
	@for src in examples/hello.basalt examples/game_loop.basalt tests/good_casts.basalt tests/good_import.basalt tests/good_lists.basalt tests/good_io.basalt tests/good_clone.basalt tests/good_cond_reassign.basalt tests/good_nested.basalt tests/good_structs.basalt tests/lexer_src1.basalt tests/lexer_src2.basalt; do \
		./$(BUILD)/basaltc --check $$src > $(BUILD)/chk_c.out 2>/dev/null; ce=$$?; \
		./$(BUILD)/bsl_checker $$src > $(BUILD)/chk_bsl.out 2>/dev/null; be=$$?; \
		diff $(BUILD)/chk_c.out $(BUILD)/chk_bsl.out || exit 1; \
		if [ $$ce -eq 0 ] && [ $$be -ne 0 ]; then echo "checker exit mismatch (want OK): $$src"; exit 1; fi; \
		if [ $$ce -ne 0 ] && [ $$be -eq 0 ]; then echo "checker exit mismatch (want ERROR): $$src"; exit 1; fi; \
		echo "check parity OK: $$src"; \
	done
	@for src in tests/bad_*.basalt; do \
		./$(BUILD)/basaltc --check $$src > $(BUILD)/chk_c.out 2>/dev/null; ce=$$?; \
		./$(BUILD)/bsl_checker $$src > $(BUILD)/chk_bsl.out 2>/dev/null; be=$$?; \
		diff $(BUILD)/chk_c.out $(BUILD)/chk_bsl.out || exit 1; \
		if [ $$ce -eq 0 ] || [ $$be -eq 0 ]; then echo "expected rejection: $$src"; exit 1; fi; \
		echo "check parity OK: $$src"; \
	done
	@echo "--- stage 1b codegen parity (Basalt codegen vs C compiler, behaviour):"
	./$(BUILD)/basaltc src/bsl/codegen_main.basalt -o $(BUILD)/bsl_codegen.c
	$(CC) -O2 -std=c11 -o $(BUILD)/bsl_codegen $(BUILD)/bsl_codegen.c -lm
	@for src in examples/hello.basalt examples/game_loop.basalt tests/good_casts.basalt tests/good_lists.basalt tests/good_io.basalt tests/good_clone.basalt tests/good_cond_reassign.basalt tests/good_import.basalt tests/good_nested.basalt tests/good_structs.basalt tests/lexer_src1.basalt tests/lexer_src2.basalt; do \
		./$(BUILD)/basaltc $$src -o $(BUILD)/cg_c.c && $(CC) -O2 -std=c11 -o $(BUILD)/cg_c $(BUILD)/cg_c.c -lm && ./$(BUILD)/cg_c > $(BUILD)/cg_c.out; ce=$$?; \
		./$(BUILD)/bsl_codegen $$src -o $(BUILD)/cg_bsl.c || exit 1; \
		$(CC) -O2 -std=c11 -o $(BUILD)/cg_bsl $(BUILD)/cg_bsl.c -lm || exit 1; \
		./$(BUILD)/cg_bsl > $(BUILD)/cg_bsl.out; be=$$?; \
		diff $(BUILD)/cg_c.out $(BUILD)/cg_bsl.out || exit 1; \
		if [ $$ce -ne 0 ] || [ $$be -ne 0 ]; then echo "codegen run mismatch: $$src ce=$$ce be=$$be"; exit 1; fi; \
		echo "codegen parity OK: $$src"; \
	done
	@echo "--- stage 1b fixed-point: the Basalt compiler compiles itself"
	./$(BUILD)/bsl_codegen src/bsl/codegen_main.basalt -o $(BUILD)/bsl_codegen2.c || exit 1
	$(CC) -O2 -std=c11 -o $(BUILD)/bsl_codegen2 $(BUILD)/bsl_codegen2.c -lm || exit 1
	./$(BUILD)/bsl_codegen2 src/bsl/codegen_main.basalt -o $(BUILD)/bsl_codegen3.c || exit 1
	$(CC) -O2 -std=c11 -o $(BUILD)/bsl_codegen3 $(BUILD)/bsl_codegen3.c -lm || exit 1
	@for src in examples/hello.basalt examples/game_loop.basalt tests/good_lists.basalt tests/good_import.basalt tests/good_nested.basalt tests/good_structs.basalt; do \
		./$(BUILD)/bsl_codegen2 $$src -o $(BUILD)/fp2.c || exit 1; \
		$(CC) -O2 -std=c11 -o $(BUILD)/fp2_prog $(BUILD)/fp2.c -lm || exit 1; \
		./$(BUILD)/fp2_prog > $(BUILD)/fp2.out; \
		./$(BUILD)/bsl_codegen3 $$src -o $(BUILD)/fp3.c || exit 1; \
		$(CC) -O2 -std=c11 -o $(BUILD)/fp3_prog $(BUILD)/fp3.c -lm || exit 1; \
		./$(BUILD)/fp3_prog > $(BUILD)/fp3.out; \
		diff $(BUILD)/fp2.out $(BUILD)/fp3.out || exit 1; \
		echo "fixed-point OK: $$src"; \
	done
	@echo "ALL TESTS PASSED"

clean:
	rm -rf $(BUILD)

.PHONY: all emit test wasm wasm-gc clean
