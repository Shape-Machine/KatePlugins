# SPDX-License-Identifier: GPL-2.0-or-later
add_library(kateplugins_hello_world MODULE helloworld.cpp)
set_target_properties(kateplugins_hello_world PROPERTIES PREFIX "")
install(TARGETS kateplugins_hello_world DESTINATION "${KDE_INSTALL_PLUGINDIR}/kf6/ktexteditor")

qt_add_resources(kateplugins_hello_world hello_world_ui
    PREFIX "/kateplugins/hello-world"
    FILES helloworldui.rc
)

target_compile_features(kateplugins_hello_world PRIVATE cxx_std_17)
target_compile_definitions(kateplugins_hello_world PRIVATE TRANSLATION_DOMAIN="kateplugins_hello_world")
target_link_libraries(kateplugins_hello_world PRIVATE
    Qt6::Widgets
    KF6::CoreAddons
    KF6::I18n
    KF6::TextEditor
    KF6::XmlGui
)
