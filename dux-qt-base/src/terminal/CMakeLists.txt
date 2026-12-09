set(GHOSTTY_VT_VERSION 1.0.2)

# An installed libghostty-vt wins. Otherwise the release tarball is built with zig; offline
# builds point FETCHCONTENT_SOURCE_DIR_GHOSTTY at an unpacked tarball and pass the unpacked
# deps tarball through GHOSTTY_ZIG_BUILD_FLAGS="--system <dir>".
find_package(ghostty-vt ${GHOSTTY_VT_VERSION} CONFIG QUIET)

if (TARGET ghostty-vt::ghostty-vt-static)
	set(GHOSTTY_VT_TARGET ghostty-vt::ghostty-vt-static)
else()
	include(FetchContent)
	FetchContent_Declare(ghostty
		URL https://release.files.ghostty.org/libghostty-vt/${GHOSTTY_VT_VERSION}/libghostty-vt-${GHOSTTY_VT_VERSION}.tar.gz
		URL_HASH SHA256=1dcafa8a3357f3a6bbf4f2696e61de611400c5469518716793dfffd35f008b3e
		EXCLUDE_FROM_ALL
	)
	FetchContent_MakeAvailable(ghostty)
	set(GHOSTTY_VT_TARGET ghostty-vt-static)
endif()

qt_add_library(quickshell-terminal STATIC
	ghosttyconfig.cpp
	keymap.cpp
	ptysession.cpp
	shellintegration.cpp
	terminalview.cpp
)

qt_add_qml_module(quickshell-terminal
	URI Quickshell.Terminal
	VERSION 0.1
	DEPENDENCIES QtQuick
)

qs_add_module_deps_light(quickshell-terminal quickshell-core)

target_link_libraries(quickshell-terminal PRIVATE Qt::Quick ${GHOSTTY_VT_TARGET})

qs_module_pch(quickshell-terminal)

target_link_libraries(quickshell PRIVATE quickshell-terminalplugin)

if (BUILD_TESTING)
	add_subdirectory(test)
endif()
