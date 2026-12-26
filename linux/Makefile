# VOIDTUNE for Linux
#   make            build both programs into build/
#   make cli        only the command, which needs no GTK
#   make test       run the tests against a fake /sys, with sanitizers
#   make install    install to /usr/local (asks for root)
#   make dist       the archive that install.sh downloads

VERSION := $(shell sed -n 's:.*<Version>\(.*\)</Version>.*:\1:p' ../VOIDTUNE.WinUI/VOIDTUNE.WinUI.csproj)
CFLAGS  ?= -O2 -g
WARN    := -Wall -Wextra -Wshadow
FLAGS    = -std=c11 -D_GNU_SOURCE -DVERSION='"$(VERSION)"' $(WARN) $(CFLAGS) $(CPPFLAGS)
CORE    := src/sys.c src/settings.c src/status.c src/nvidia.c
HEADERS := $(wildcard src/*.h)

all: cli gui
cli: build/voidtune
gui: build/voidtune-gtk

build/voidtune: src/main.c $(CORE) $(HEADERS) | build
	$(CC) $(FLAGS) src/main.c $(CORE) -o $@ $(LDFLAGS) -ldl

build/voidtune-gtk: src/gui.c $(CORE) $(HEADERS) | build
	$(CC) $(FLAGS) $$(pkg-config --cflags gtk4) src/gui.c $(CORE) -o $@ $(LDFLAGS) $$(pkg-config --libs gtk4) -ldl

build/voidtune-test: src/main.c $(CORE) $(HEADERS) | build
	$(CC) $(FLAGS) -fsanitize=address,undefined -fno-sanitize-recover=all src/main.c $(CORE) -o $@ -ldl

build:
	mkdir -p $@

test: build/voidtune-test
	sh tests/test.sh build/voidtune-test

install: all
	sh install.sh --from .

uninstall:
	sh install.sh --uninstall

dist: all
	tar -czf build/voidtune-linux-x86_64.tar.gz build/voidtune build/voidtune-gtk data install.sh
	cd build && sha256sum voidtune-linux-x86_64.tar.gz > voidtune-linux-x86_64.tar.gz.sha256

clean:
	rm -rf build

.PHONY: all cli gui test install uninstall dist clean
