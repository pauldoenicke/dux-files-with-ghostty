qt_add_library(quickshell-wayland-fallback STATIC
	toplevel.cpp
	background_effect.cpp
)

qt_add_qml_module(quickshell-wayland-fallback
	URI Quickshell.Wayland
	VERSION 0.1
	DEPENDENCIES QtQuick
)

qs_add_module_deps_light(quickshell-wayland-fallback quickshell-core)

target_link_libraries(quickshell-wayland-fallback PRIVATE Qt::Quick)

qs_module_pch(quickshell-wayland-fallback SET large)

target_link_libraries(quickshell PRIVATE quickshell-wayland-fallbackplugin)

if (BUILD_TESTING)
	add_subdirectory(test)
endif()
