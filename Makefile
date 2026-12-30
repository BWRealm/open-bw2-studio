.DEFAULT_GOAL := build
CMAKE ?= cmake
CTEST ?= ctest
JOBS ?= 4
BUILD ?= build/source
CMAKE_ARGS ?=
PYTHON ?= python3

.PHONY: configure build test package run hooks check
configure:
	$(CMAKE) -S . -B "$(BUILD)" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DSTUDIO_SDK_ROOT:PATH= $(CMAKE_ARGS)

build: configure
	$(CMAKE) --build "$(BUILD)" --config Release --parallel $(JOBS)

test: build
	$(CTEST) --test-dir "$(BUILD)" -C Release --output-on-failure

run: build
	$(CMAKE) --build "$(BUILD)" --config Release --target run_studio

package: test
	$(CMAKE) --build "$(BUILD)" --config Release --target studio_package

check:
	$(PYTHON) tools/check_tree.py --history

hooks:
	lefthook install
