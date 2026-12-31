CC ?= cc
CFLAGS = -std=c99 -Wall -Wextra -O2 -Isrc
SRC = src/main.c src/lexer.c src/parser.c src/codegen.c src/typecheck.c
OUT = basaltc

all: $(OUT)

$(OUT): $(SRC)
	$(CC) $(CFLAGS) $(SRC) -o $(OUT)

clean:
	rm -f $(OUT) out.c basalt_app
