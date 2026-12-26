CC     := clang
FLAGS  := -std=gnu17 -arch arm64 -mmacosx-version-min=13.0 -Wall -Wextra -Werror
LIBS   := -framework IOKit -framework CoreFoundation -lobjc
SRC    := $(wildcard src/*.c)
BIN    := $(HOME)/.local/bin/coolpad

.PHONY: build test install release clean
build: build/coolpad

build/coolpad: $(SRC) $(wildcard src/*.h)
	@mkdir -p build
	$(CC) $(FLAGS) -Oz -flto -fvisibility=hidden $(SRC) $(LIBS) -Wl,-dead_strip -o $@
	strip $@ && codesign -s - -f $@

test:
	@mkdir -p build
	$(CC) $(FLAGS) -g -fsanitize=address,undefined src/core.c tests/test.c -o build/test
	build/test

install: build
	@mkdir -p $(dir $(BIN))
	install -m 755 build/coolpad $(BIN)
	$(BIN) setup

release: test build
	tar --uid 0 --gid 0 --uname root --gname wheel --no-xattrs --no-mac-metadata -czf build/coolpad.tar.gz -C build coolpad
	cd build && shasum -a 256 coolpad.tar.gz > coolpad.tar.gz.sha256

clean:
	rm -rf build
