CC ?= clang
CFLAGS = -std=gnu11 -O3 -Wall -Wextra -Icore

build/tknative-cli: cli/main.c $(wildcard core/*.c core/*.h)
	mkdir -p build
	$(CC) $(CFLAGS) -o $@ cli/main.c core/*.c -lm

clean:
	rm -rf build

.PHONY: clean
