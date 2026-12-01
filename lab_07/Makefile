# Лабораторная работа 7, вариант 2
CC = gcc
CFLAGS = -std=c99 -Wall -Werror -Wpedantic -Wextra -Wvla -O0
CPPFLAGS = -Iinc

COMMON_OBJ = build/tree.o build/hash.o build/io.o
APP_OBJ = build/main.o build/catalog.o build/graph.o $(COMMON_OBJ)
BENCH_OBJ = build/bench.o $(COMMON_OBJ)

all: app

app: app.exe

bench: bench.exe

app.exe: $(APP_OBJ)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

bench.exe: $(BENCH_OBJ)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

build/%.o: src/%.c
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

clean:
	rm -rf build
	rm -f app.exe bench.exe bst.dot bst.png avl.dot avl.png

-include $(wildcard build/*.d)

.PHONY: all app bench clean
