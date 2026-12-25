# KatePlugins

- One open-source repo for native Kate plugins. Target C++17, Qt 6, and KDE Frameworks 6. Use public Qt and KTextEditor APIs.
- The root CMake project handles common dependencies. Each implemented plugin lives in `plugins/<name>/` and owns its CMake target, metadata, source, UI resources, and usage README. Give targets unique `kateplugins_` names and install them in the `kf6/ktexteditor` namespace.
- Keep plugins independent. Add shared code once multiple plugins need it. Keep small plugins flat and add subdirectories when there is enough code to warrant them.
- Prefix every plugin display name in Kate with `Shape Machine `. Use the same name in documentation and when the plugin name appears in its UI.
- Shape Machine Hello World is the installation and lifecycle smoke test. Shape Machine Terminal in Editor uses one Konsole KPart per terminal in Kate's editor area. Keep plugin and action IDs stable across display name changes so Kate preserves settings and shortcuts.
- Register each plugin with `install_kate_plugin()` so CMake tracks its installed path. The Makefile installs to the system Qt plugin directory, uninstalls existing copies before replacement, and supports `DESTDIR` staging. Keep the root plugin index and build instructions current.
- Verify build and staged installation before calling changes done. For UI changes, exercise activation, the feature, and deactivation in Kate when possible.
