find_package(Qt6 REQUIRED COMPONENTS Gui)

add_executable(zaro_media_tests
    QtMessageLog.cpp
    test_gpu_compositor.cpp
    test_probe.cpp
    test_make_proxy.cpp
    test_smart_export.cpp
    test_render_sequence.cpp
    test_output_kinds.cpp
    test_video_decoder.cpp
    test_alpha_export.cpp
    test_bit_depth.cpp
    test_ffmpeg_build.cpp
    test_audio_decoder.cpp
    test_frame_types.cpp
)

target_link_libraries(zaro_media_tests
    PRIVATE
        zaro::platform_ffmpeg
        zaro::platform_qrhi
        Qt6::Gui
        zaro::warnings
        Catch2::Catch2WithMain
)

# Tests locate the generated fixtures through this, so they can run from any
# working directory -- including from ctest, which does not promise one.
target_include_directories(zaro_media_tests PRIVATE ${CMAKE_SOURCE_DIR}/core/tests)

target_compile_definitions(zaro_media_tests PRIVATE
    ZARO_SCRATCH_DIR="${CMAKE_CURRENT_BINARY_DIR}"
    ZARO_TESTDATA_DIR="${CMAKE_SOURCE_DIR}/testdata/media"
)

# The GPU tests need a platform plugin even though they never open a window.
# Setting it here means ctest works without the caller knowing that.
catch_discover_tests(zaro_media_tests
    TEST_SPEC "~[.]"
    PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# cutreel-script as a script drives it: a render, and input ended straight
# after it. The tool's own loop -- stdin on a thread, every line written on
# one, renders waited for at the end -- is not in the library the core tests
# drive, so it is tested here, by running it. Here rather than beside the
# tool because tests can only be added once testing is on.
add_test(NAME cutreel_script_render
    COMMAND ${CMAKE_COMMAND}
        -DCUT=$<TARGET_FILE:cutreel-cut>
        -DSCRIPT=$<TARGET_FILE:cutreel-script>
        -DMEDIA=${CMAKE_SOURCE_DIR}/testdata/media/shaky_texture.mov
        -DSOUND=${CMAKE_SOURCE_DIR}/testdata/media/sync_click_flash.mov
        -DWORK=${CMAKE_CURRENT_BINARY_DIR}/cutreel-script-render
        -P ${CMAKE_SOURCE_DIR}/tools/cutreel-script/test_render.cmake)
