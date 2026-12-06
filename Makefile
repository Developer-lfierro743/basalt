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

# Compile a .bsl file to C11:  make emit SRC=examples/hello.bsl OUT=build/hello.c
emit: $(BUILD)/basaltc
	./$(BUILD)/basaltc $(SRC) -o $(OUT)

# WASM Phase A (plain wasm32 MVP via clang from generated C; see
# docs/wasm-gc-plan.md). basaltc --wasm emits a no-libc C runtime whose only
# host imports are basalt.print_*; allocation is a bump arena and free() is a
# no-op inside the instance. Runs the result under Node:
wasm: $(BUILD)/basaltc
	./$(BUILD)/basaltc --wasm examples/hello.bsl -o $(BUILD)/hello_wasm.c
	clang --target=wasm32 -nostdlib -Os -msign-ext -Wl,--no-entry -Wl,--export=main -Wl,--export-memory -o $(BUILD)/hello.wasm $(BUILD)/hello_wasm.c
	node tools/run-wasm.js $(BUILD)/hello.wasm
	./$(BUILD)/basaltc --wasm examples/game_loop.bsl -o $(BUILD)/game_loop_wasm.c
	clang --target=wasm32 -nostdlib -Os -msign-ext -Wl,--no-entry -Wl,--export=main -Wl,--export-memory -o $(BUILD)/game_loop.wasm $(BUILD)/game_loop_wasm.c
	node tools/run-wasm.js $(BUILD)/game_loop.wasm

test: $(BUILD)/basaltc
	./$(BUILD)/basaltc examples/hello.bsl -o $(BUILD)/hello.c
	$(CC) -O2 -std=c11 -Wall -Wextra -o $(BUILD)/hello $(BUILD)/hello.c -lm
	./$(BUILD)/hello
	./$(BUILD)/basaltc examples/game_loop.bsl -o $(BUILD)/game_loop.c
	$(CC) -O2 -std=c11 -Wall -Wextra -o $(BUILD)/game_loop $(BUILD)/game_loop.c -lm
	./$(BUILD)/game_loop
	@echo "--- bad programs must FAIL:"
	@for f in tests/bad_*.bsl; do \
		if ./$(BUILD)/basaltc $$f -o $(BUILD)/bad.c 2>/dev/null; then echo "UNEXPECTED PASS: $$f"; exit 1; \
		else echo "correctly rejected: $$f"; fi; \
	done
	@echo "--- extra good programs must produce expected output:"
	./$(BUILD)/basaltc tests/good_casts.bsl -o $(BUILD)/good_casts.c
	$(CC) -O2 -std=c11 -o $(BUILD)/good_casts $(BUILD)/good_casts.c -lm
	./$(BUILD)/good_casts > $(BUILD)/good_casts.out
	printf '2\n200\n1\nstopped at 3\nsmall ok\n' | diff - $(BUILD)/good_casts.out
	./$(BUILD)/basaltc tests/good_import.bsl -o $(BUILD)/good_import.c
	$(CC) -O2 -std=c11 -o $(BUILD)/good_import $(BUILD)/good_import.c -lm
	./$(BUILD)/good_import > $(BUILD)/good_import.out
	printf '25 and 42\n' | diff - $(BUILD)/good_import.out
	@echo "ALL TESTS PASSED"

clean:
	rm -rf $(BUILD)

.PHONY: all emit test wasm clean
