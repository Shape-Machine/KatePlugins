# SPDX-License-Identifier: GPL-2.0-or-later
BUILD_DIR ?= build
PREFIX ?= $(abspath $(BUILD_DIR)/install)
KATE ?= kate
CMAKE_ARGS ?=

.PHONY: all configure build install run clean

all: build

configure:
	cmake -S . -B "$(BUILD_DIR)" -DCMAKE_INSTALL_PREFIX="$(abspath $(PREFIX))" $(CMAKE_ARGS)

build: configure
	cmake --build "$(BUILD_DIR)" --parallel

install: build
	cmake --install "$(BUILD_DIR)"

run: install
	. "$(BUILD_DIR)/prefix.sh" && exec "$(KATE)" --startanon

clean:
	cmake --build "$(BUILD_DIR)" --target clean
