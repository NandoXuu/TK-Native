# make            interpreter build (safe to share)
# make recomp     personal build with blocks recorded from your own disc
CC ?= clang
CFLAGS = -std=c11 -O2 -Wall -Wextra -Icore
CORE = $(filter-out core/no_blocks.c,$(wildcard core/*.c))
HEADERS = $(wildcard core/*.h)

all: build/tknative-cli

build/tknative-cli: cli/main.c $(CORE) core/no_blocks.c $(HEADERS)
	mkdir -p build
	$(CC) $(CFLAGS) -o $@ cli/main.c $(CORE) core/no_blocks.c -lm

build/obj/%.o: build/gen/%.c $(HEADERS)
	mkdir -p build/obj
	$(CC) -std=c11 -O1 -fPIC -Icore -c $< -o $@

GEN = $(patsubst build/gen/%.c,build/obj/%.o,$(wildcard build/gen/*.c))

recomp: $(GEN)
	@test -n "$(GEN)" || (echo "run tools/generate.py first" && false)
	$(CC) $(CFLAGS) -o build/tknative-recomp cli/main.c $(CORE) $(GEN) -lm

clean:
	rm -rf build

.PHONY: all recomp clean
