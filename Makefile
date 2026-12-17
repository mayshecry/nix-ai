CC=gcc
CFLAGS=-O3 -march=native -flto -std=c11 -Wall -Wextra -Wpedantic -Werror -DNDEBUG -D_GNU_SOURCE -D_POSIX_C_SOURCE=200809L -pthread
CFLAGS += $(shell pkg-config --cflags libcurl json-c openssl libxml-2.0)
LDFLAGS=-flto $(shell pkg-config --libs libcurl json-c openssl libxml-2.0)
TARGET=nix-ai.bin
SRC=$(wildcard src/*.c)

all: $(TARGET)

$(TARGET): $(SRC) src/app.h
	$(CC) $(CFLAGS) -o $(TARGET) $(SRC) $(LDFLAGS)

# Build and run from the MSYS2 MSYS shell (not UCRT64/MinGW): the application
# relies on POSIX process, terminal, and descriptor APIs provided by msys-2.0.dll.
windows-msys2:
	$(CC) -O2 -std=c11 -Wall -Wextra -Wpedantic -Werror -D_GNU_SOURCE -D_POSIX_C_SOURCE=200809L -DNIX_WINDOWS -pthread \
	  $$(pkg-config --cflags libcurl json-c openssl libxml-2.0) \
	  -o nix-ai.exe $(SRC) $$(pkg-config --libs libcurl json-c openssl libxml-2.0)

clean:
	rm -f $(TARGET) nix-ai.exe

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

.PHONY: format format-check windows-msys2
