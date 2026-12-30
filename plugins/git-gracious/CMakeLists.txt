# SPDX-License-Identifier: GPL-2.0-or-later
find_package(Qt6 6.5 REQUIRED COMPONENTS Concurrent)
find_package(KF6Bookmarks 6.0 REQUIRED)
find_package(KF6ColorScheme 6.0 REQUIRED)
find_package(KF6Config 6.0 REQUIRED)

add_library(kateplugins_git_gracious MODULE
    commitdialog.cpp diffwidget.cpp foldermenu.cpp gitgracious.cpp gitstatus.cpp historywidget.cpp
)
set_target_properties(kateplugins_git_gracious PROPERTIES PREFIX "")
install_kate_plugin(kateplugins_git_gracious)

qt_add_resources(kateplugins_git_gracious git_gracious_ui
    PREFIX "/kateplugins/git-gracious"
    FILES gitgraciousui.rc
)

target_compile_features(kateplugins_git_gracious PRIVATE cxx_std_17)
target_compile_definitions(kateplugins_git_gracious PRIVATE TRANSLATION_DOMAIN="kateplugins_git_gracious")
target_link_libraries(kateplugins_git_gracious PRIVATE
    Qt6::Concurrent
    Qt6::Widgets
    KF6::Bookmarks
    KF6::ColorScheme
    KF6::ConfigCore
    KF6::CoreAddons
    KF6::I18n
    KF6::TextEditor
    KF6::XmlGui
)
