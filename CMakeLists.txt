# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.22)
project(KatePlugins LANGUAGES CXX)

find_package(ECM 6.0 REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH "${ECM_MODULE_PATH}")
include(KDEInstallDirs6)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
find_package(KF6 6.0 REQUIRED COMPONENTS CoreAddons I18n TextEditor XmlGui)

function(install_kate_plugin target)
    install(TARGETS ${target} DESTINATION "${KDE_INSTALL_PLUGINDIR}/kf6/ktexteditor")
    set_property(GLOBAL APPEND PROPERTY KATE_PLUGIN_FILES
        "${KDE_INSTALL_FULL_PLUGINDIR}/kf6/ktexteditor/$<TARGET_FILE_NAME:${target}>"
    )
endfunction()

add_subdirectory(plugins/hello-world)
add_subdirectory(plugins/terminal-in-editor)
add_subdirectory(plugins/git-gracious)

get_property(plugin_files GLOBAL PROPERTY KATE_PLUGIN_FILES)
list(JOIN plugin_files "\n" plugin_files)
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/kate-plugin-files.txt" CONTENT "${plugin_files}\n")
