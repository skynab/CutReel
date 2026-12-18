# How the hosts render for scripts: FFmpeg's encoders, and Qt's font engine for
# text, the same pair the export dialog renders with.
#
# The one piece of scripting that links an encoder, and kept out of zaro_script
# so the catalogue itself never does. The catalogue takes a renderer the way it
# takes a prober: the headless tool and the app each hand this one in.
add_library(zaro_script_render src/FFmpegRenderer.cpp)
add_library(zaro::script_render ALIAS zaro_script_render)

target_include_directories(zaro_script_render
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_link_libraries(zaro_script_render
    PUBLIC  zaro::script
    PRIVATE zaro::platform_ffmpeg zaro::platform_qtext zaro::warnings
)
