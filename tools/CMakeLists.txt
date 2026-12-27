# Cli.h, plus the generated version header it reads. Every tool links this so
# that --version reports the same number the app's title bar shows.
add_library(zaro_tool_cli INTERFACE)
target_include_directories(zaro_tool_cli INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zaro_tool_cli INTERFACE zaro::version)

add_executable(cutreel-probe cutreel-probe/main.cpp)
target_link_libraries(cutreel-probe PRIVATE zaro_tool_cli zaro::platform_ffmpeg zaro::warnings)

add_executable(cutreel-frame cutreel-frame/main.cpp)
target_link_libraries(cutreel-frame PRIVATE zaro_tool_cli zaro::platform_ffmpeg zaro::warnings)

add_executable(cutreel-cut cutreel-cut/main.cpp)
target_link_libraries(cutreel-cut PRIVATE zaro_tool_cli zaro::platform_ffmpeg zaro::warnings)

# cutreel-render constructs a QGuiApplication itself -- Qt's font engine needs one
# even with no window -- so it finds Qt rather than inheriting it. A library
# that built one behind its caller's back would fight whatever the caller had
# already made.
find_package(Qt6 REQUIRED COMPONENTS Gui)

# Links Qt Gui for the text rasteriser. An export that silently dropped every
# title would be the worst kind of wrong: a file that looks finished and is not.
add_executable(cutreel-render cutreel-render/main.cpp)
target_link_libraries(cutreel-render
    PRIVATE zaro_tool_cli zaro::platform_ffmpeg zaro::platform_qtext Qt6::Gui zaro::warnings)

# Interchange needs no media and no toolkit: it is a file conversion.
add_executable(cutreel-otio cutreel-otio/main.cpp)
target_link_libraries(cutreel-otio PRIVATE zaro_tool_cli zaro::core zaro::warnings)

add_executable(cutreel-premiere cutreel-premiere/main.cpp)
target_link_libraries(cutreel-premiere PRIVATE zaro_tool_cli zaro::core zaro::warnings)

# A separate tool rather than a flag on that one. FCPXML and FCP7 XML share a
# vendor and nothing else, and a `--flavour` argument on one command would read
# as two spellings of one format rather than the two unrelated formats they are.
add_executable(cutreel-finalcut cutreel-finalcut/main.cpp)
target_link_libraries(cutreel-finalcut PRIVATE zaro_tool_cli zaro::core zaro::warnings)

# Scripts drive a project through the method catalogue, one JSON-RPC request
# a line on stdin. FFmpeg probes what a script imports and encodes what it
# renders; Qt Gui is the font engine a render draws titles with, made only
# once a script asks for a render.
add_executable(cutreel-script cutreel-script/main.cpp)
target_link_libraries(cutreel-script
    PRIVATE zaro_tool_cli zaro::script zaro::script_render zaro::platform_ffmpeg Qt6::Gui
            zaro::warnings)

add_executable(cutreel-play cutreel-play/main.cpp)
target_link_libraries(cutreel-play
    PRIVATE zaro_tool_cli zaro::platform_ffmpeg zaro::platform_sdl zaro::platform_qrhi zaro::warnings)

# The command-line tools ship alongside the app: the verification scripts drive
# them, and they are the only way to use the renderer without a display.
set(CUTREEL_TOOLS cutreel-probe cutreel-frame cutreel-cut cutreel-render cutreel-otio cutreel-premiere
    cutreel-finalcut cutreel-play cutreel-script)

include(GNUInstallDirs)
install(TARGETS ${CUTREEL_TOOLS}
    RUNTIME_DEPENDENCY_SET zaro_runtime_deps
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime)

# On Linux the tools carry their libraries with them, and this is how they find
# them: a relative RPATH, resolved against the executable rather than against
# the machine. It is what makes the same binary work from an unpacked tarball
# in a home directory and from /usr/bin after a .deb -- bin/../lib/cutreel
# either way. See cmake/Packaging.cmake for what fills that directory.
#
# Not on macOS, which uses @loader_path and has its own deployment tool, and
# not on Windows, which has no such concept and looks beside the executable.
if(UNIX AND NOT APPLE)
    set_target_properties(${CUTREEL_TOOLS} PROPERTIES INSTALL_RPATH "${ZARO_PRIVATE_RPATH}")
endif()
