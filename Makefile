CC=gcc
CFLAGS=-O3 -march=native -flto -std=c11 -Wall -Wextra -Wpedantic -Werror -DNDEBUG -D_GNU_SOURCE -D_POSIX_C_SOURCE=200809L
CFLAGS += $(shell pkg-config --cflags libcurl json-c openssl libxml-2.0)
LDFLAGS=-flto $(shell pkg-config --libs libcurl json-c openssl libxml-2.0)
TARGET=nix-ai.bin
SRC=$(wildcard src/*.c)

all: $(TARGET)

$(TARGET): $(SRC) src/app.h
	$(CC) $(CFLAGS) -o $(TARGET) $(SRC) $(LDFLAGS)

clean:
	rm -f $(TARGET)

install: $(TARGET)
	install -d /usr/local/lib/nix-ai /usr/local/bin
	install -m 755 nix-ai $(TARGET) /usr/local/lib/nix-ai/
	cp -r src Makefile /usr/local/lib/nix-ai/
	ln -sfn /usr/local/lib/nix-ai/nix-ai /usr/local/bin/nix-ai

.PHONY: all clean install

test: $(TARGET)
	python3 tests/agent.py
	python3 tests/private.py
	python3 tests/service.py
	python3 tests/cloud.py
	python3 tests/markdown.py

.PHONY: test

CLANG_FORMAT ?= clang-format
FORMAT_SRC := $(sort $(wildcard src/*.c src/*.h))

format:
	$(CLANG_FORMAT) -i $(FORMAT_SRC)

format-check:
	$(CLANG_FORMAT) --dry-run --Werror $(FORMAT_SRC)

.PHONY: format format-check
