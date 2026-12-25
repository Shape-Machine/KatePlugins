# KatePlugins

A collection of native plugins for the KDE Kate editor.

| Plugin | Status |
| --- | --- |
| [Shape Machine Hello World](plugins/hello-world/) | Smoke test that adds a greeting action to Kate |
| [Shape Machine Editor Tabs](plugins/editor-tabs/) | Planned |

## Requirements

Use a Qt 6 / KDE Frameworks 6 build of Kate and matching development libraries. Building requires a C++17 compiler, CMake 3.22+, Extra CMake Modules 6+, Qt 6.5+ Widgets, and KF6 6.0+ CoreAddons, I18n, TextEditor, and XmlGui. The Makefile requires GNU Make.

On Arch Linux or CachyOS, the packages are `kate`, `gcc`, `cmake`, `make`, `extra-cmake-modules`, `qt6-base`, `kcoreaddons`, `ki18n`, `ktexteditor`, and `kxmlgui`.

## Local workflow

| Command | Result |
| --- | --- |
| `make` | Configure and build in `build/` |
| `make install` | Build and install under `build/install/` |
| `make run` | Install and open a fresh Kate instance with the local plugin path |
| `make clean` | Clean compiled outputs in the configured build directory |

Override `BUILD_DIR`, `PREFIX`, `KATE`, or `CMAKE_ARGS` on the command line. For example, `make run BUILD_DIR=build/debug CMAKE_ARGS=-DCMAKE_BUILD_TYPE=Debug`.

The same workflow is available directly through CMake.

```sh
cmake -S . -B build -DCMAKE_INSTALL_PREFIX="$PWD/build/install"
cmake --build build --parallel
cmake --install build
. build/prefix.sh
kate --startanon
```

In Kate, open **Settings → Configure Kate → Plugins**, enable **Shape Machine Hello World**, and choose **Tools → Say Hello**.

## License

[GPL-2.0-or-later](LICENSE)
