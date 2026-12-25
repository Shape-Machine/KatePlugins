# SPDX-License-Identifier: GPL-2.0-or-later
BUILD_DIR ?= build
CMAKE_ARGS ?=
INSTALL_PRIVILEGE = $(if $(DESTDIR),,sudo)
PLUGIN_FILES = $(BUILD_DIR)/kate-plugin-files.txt

.PHONY: all configure build install uninstall clean

all: build

configure:
	cmake -S . -B "$(BUILD_DIR)" $(CMAKE_ARGS) -DCMAKE_INSTALL_PREFIX=/usr -DKDE_INSTALL_USE_QT_SYS_PATHS=ON

build: configure
	cmake --build "$(BUILD_DIR)" --parallel

install: build
	@while IFS= read -r path; do \
		if [ -e "$(DESTDIR)$$path" ] || [ -L "$(DESTDIR)$$path" ]; then \
			$(MAKE) --no-print-directory uninstall || exit $$?; \
			break; \
		fi; \
	done < "$(PLUGIN_FILES)"
	$(INSTALL_PRIVILEGE) cmake -E env "DESTDIR=$(DESTDIR)" cmake --install "$(BUILD_DIR)"

uninstall: configure
	@while IFS= read -r path; do \
		file="$(DESTDIR)$$path"; \
		if [ -e "$$file" ] || [ -L "$$file" ]; then \
			$(INSTALL_PRIVILEGE) cmake -E rm -- "$$file" || exit $$?; \
			printf 'Removed %s\n' "$$file"; \
		fi; \
	done < "$(PLUGIN_FILES)"

clean:
	cmake --build "$(BUILD_DIR)" --target clean
