BUILD ?= build
PREFIX ?= $(HOME)/.local
JOBS ?= 2

.PHONY: all test install clean
all:
	cmake -S . -B "$(BUILD)" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$(PREFIX)"
	cmake --build "$(BUILD)" -j "$(JOBS)"
test: all
	ctest --test-dir "$(BUILD)" --output-on-failure
install: test
	cmake --install "$(BUILD)"
clean:
	cmake -E rm -rf "$(BUILD)"
