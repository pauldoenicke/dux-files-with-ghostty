qt_add_library(quickshell-widgets STATIC
	cliprect.cpp
	wrapper.cpp
	marginwrapper.cpp
	textdecorations.cpp
	textminimap.cpp
)

qt_add_qml_module(quickshell-widgets
	URI Quickshell.Widgets
	VERSION 0.1
	QML_FILES
		IconImage.qml
		ClippingRectangle.qml
		WrapperItem.qml
		WrapperMouseArea.qml
		WrapperRectangle.qml
		ClippingWrapperRectangle.qml
		ClippingWrapperRectangleInternal.qml
)

# Direct3D and Metal take their own variant. PRECOMPILE only applies to HLSL,
# where it needs fxc on the build host.
if (WIN32)
	set(SHADER_VARIANTS NOMSL)
elseif (APPLE)
	set(SHADER_VARIANTS NOHLSL)
else()
	set(SHADER_VARIANTS NOHLSL NOMSL PRECOMPILE)
endif()

qt6_add_shaders(quickshell-widgets "widgets-cliprect"
	${SHADER_VARIANTS} BATCHABLE OPTIMIZED QUIET
	PREFIX "/Quickshell/Widgets"
	FILES shaders/cliprect.frag
	OUTPUTS shaders/cliprect.frag.qsb
)

qt6_add_shaders(quickshell-widgets "widgets-cliprect-ub"
	${SHADER_VARIANTS} BATCHABLE OPTIMIZED QUIET
	PREFIX "/Quickshell/Widgets"
	FILES shaders/cliprect.frag
	OUTPUTS shaders/cliprect-ub.frag.qsb
	DEFINES CONTENT_UNDER_BORDER
)

qs_module_pch(quickshell-widgets)

target_link_libraries(quickshell-widgets PRIVATE Qt::Quick)
target_link_libraries(quickshell PRIVATE quickshell-widgetsplugin)

if (BUILD_TESTING)
	add_subdirectory(test)
endif()
