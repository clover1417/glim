BUILD ?= build
PREFIX ?= $(HOME)/.local
JOBS ?= 2

.PHONY: all test install clean portable
all:
	cmake -S . -B "$(BUILD)" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$(PREFIX)"
	cmake --build "$(BUILD)" -j "$(JOBS)"
test: all
	ctest --test-dir "$(BUILD)" --output-on-failure
install: test
	cmake --install "$(BUILD)"
CONTAINER ?= $(shell command -v podman || command -v docker)
PORTABLE_IMAGE ?= $(if $(filter x86_64,$(shell uname -m)),archlinux:latest,debian:stable)
portable:
	@test -n "$(CONTAINER)" || { echo "Install Podman or Docker to build in a clean environment." >&2; exit 1; }
	mkdir -p "$(BUILD)/dist"
	$(CONTAINER) run --rm -v "$(CURDIR):/src:ro" -v "$(abspath $(BUILD))/dist:/out" \
	    -e CMAKE_BUILD_PARALLEL_LEVEL="$(JOBS)" -w /src "$(PORTABLE_IMAGE)" bash -ec \
	    'sh tests/desktops/packages.sh portable && bash tools/linux.sh --build /build /out'
clean:
	cmake -E rm -rf "$(BUILD)"
