function (qs_test name)
	add_executable(${name} ${ARGN})
	target_link_libraries(${name} PRIVATE Qt::Quick Qt::Test quickshell-terminal quickshell-core quickshell-window quickshell-ui quickshell-io ${GHOSTTY_VT_TARGET})
	add_test(NAME ${name} WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}" COMMAND $<TARGET_FILE:${name}>)
endfunction()

qs_test(shellintegration shellintegration.cpp)
qs_test(ptysession ptysession.cpp)
qs_test(ghosttyconfig ghosttyconfig.cpp)
