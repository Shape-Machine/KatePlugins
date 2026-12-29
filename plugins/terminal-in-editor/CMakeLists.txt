# SPDX-License-Identifier: GPL-2.0-or-later
find_package(KF6Config 6.0 REQUIRED)
find_package(KF6Parts 6.0 REQUIRED)

add_library(kateplugins_terminal_in_editor MODULE terminalineditor.cpp)
# Kate uses the installed filename as the plugin ID in session settings.
set_target_properties(kateplugins_terminal_in_editor PROPERTIES PREFIX "" OUTPUT_NAME "kateplugins_editor_tabs")
install_kate_plugin(kateplugins_terminal_in_editor)

qt_add_resources(kateplugins_terminal_in_editor terminal_in_editor_ui
    PREFIX "/kateplugins/terminal-in-editor"
    FILES terminalineditorui.rc
)

target_compile_features(kateplugins_terminal_in_editor PRIVATE cxx_std_17)
target_compile_definitions(kateplugins_terminal_in_editor PRIVATE TRANSLATION_DOMAIN="kateplugins_terminal_in_editor")
target_link_libraries(kateplugins_terminal_in_editor PRIVATE
    Qt6::Widgets
    KF6::ConfigCore
    KF6::CoreAddons
    KF6::I18n
    KF6::Parts
    KF6::TextEditor
    KF6::XmlGui
)
