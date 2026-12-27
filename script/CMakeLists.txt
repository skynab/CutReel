# Scripting: the method catalogue scripts drive the editor through.
#
# Qt-free and decoder-free, like core, so the headless cutreel-script tool can
# link it with nothing more than FFmpeg's probe, and so it can be tested on a
# machine with no display. The JSON library stays private: the public header
# speaks strings, and nothing that links this has to know what parsed them.
# core found or fetched nlohmann_json already. A fetched one is a global
# target; a found one is imported, and an imported target is visible only in
# the directory that found it -- so this one asks again.
if(NOT TARGET nlohmann_json::nlohmann_json)
    find_package(nlohmann_json 3.11 REQUIRED)
endif()

add_library(zaro_script
    src/Jobs.cpp
    src/Methods.cpp
    src/Session.cpp
    src/Wire.cpp
)
add_library(zaro::script ALIAS zaro_script)

target_include_directories(zaro_script
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
# Renders run on a thread of the session's own.
find_package(Threads REQUIRED)

# ui-core for the action catalogue: which actions a script may run is part of
# the contract, so the catalogue reads it rather than keeping a list of its own.
target_link_libraries(zaro_script
    PUBLIC  zaro::core
    PRIVATE zaro::ui_core zaro::warnings nlohmann_json::nlohmann_json Threads::Threads
)
