# KatePlugins

A collection of native plugins for the KDE Kate editor.

| Plugin | Status |
| --- | --- |
| [Shape Machine Hello World](plugins/hello-world/) | Smoke test that adds a greeting action to Kate |
| [Shape Machine Terminal in Editor](plugins/terminal-in-editor/) | Opens Konsole terminals in editor tabs from Kate’s current Filesystem folder |
| [Shape Machine Git Gracious](plugins/git-gracious/) | Shows Git changes, branch and file history, and supports staging and conventional commits |

## Requirements

Use a Qt 6 / KDE Frameworks 6 build of Kate and matching development libraries. Building requires a C++17 compiler, CMake 3.22+, Extra CMake Modules 6+, Qt 6.5+ Widgets, and KF6 6.0+ Bookmarks, ColorScheme, Config, CoreAddons, I18n, Parts, TextEditor, and XmlGui. The Makefile requires GNU Make.

On Arch Linux or CachyOS, the packages are `kate`, `gcc`, `cmake`, `make`, `extra-cmake-modules`, `qt6-base`, `kbookmarks`, `kcolorscheme`, `kconfig`, `kcoreaddons`, `ki18n`, `kparts`, `ktexteditor`, and `kxmlgui`. Terminal in Editor uses `konsole` at runtime. Git Gracious uses the system `git`.

## Build and install

| Command | Result |
| --- | --- |
| `make` | Configure and build in `build/` |
| `make install` | Build, uninstall any existing copies of these plugins, and install to the system Qt plugin directory |
| `make uninstall` | Remove the installed plugins from this project |
| `make clean` | Clean compiled outputs in the configured build directory |

Installation and removal use `sudo` for system writes. On CachyOS, the plugins are installed under `/usr/lib/qt6/plugins/kf6/ktexteditor/`.

Quit all Kate instances after installing or removing plugins and reopen Kate from the application menu. To try the installed plugin, open **Settings → Configure Kate → Plugins**, enable **Shape Machine Hello World**, and choose **Tools → Say Hello**.

Use `BUILD_DIR` and `CMAKE_ARGS` to customize the build. For an unprivileged staged install, set `DESTDIR` to an absolute staging directory and use the same value for uninstall.

## License

[GPL-2.0-or-later](LICENSE)
