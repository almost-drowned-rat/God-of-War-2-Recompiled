# God of War II, native. Build with engine/tools/port.py, which generates the
# dispatch table and drives this file. (From engine/templates/game.)

cmake_minimum_required(VERSION 3.20)
project(gow2_port LANGUAGES CXX)
set(PS2_GENERATED_DIR "" CACHE PATH "dispatch.cpp, from engine/tools/port.py")

# The toolkit's settings for every port (engine/host/port_defaults.cmake, since 12-14): RC on Windows, /MT, source
# names from the repository's root, no fused multiply-add on any compiler (this file's own block had it for clang-cl
# only - MinGW and Linux fused, consolidation C.18). Before the engine's libraries: they build so too.
include(${CMAKE_CURRENT_LIST_DIR}/../../../engine/host/port_defaults.cmake)
ps2_port_defaults(ROOT ${CMAKE_CURRENT_LIST_DIR}/../../..)

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../../../engine/host ${CMAKE_BINARY_DIR}/ps2host)

ps2_add_port(gow2
    GAME ${CMAKE_CURRENT_LIST_DIR}/..
    GENERATED ${PS2_GENERATED_DIR}
    TRANSLATED ${CMAKE_CURRENT_LIST_DIR}/../src/lifted
    SOURCES ${CMAKE_CURRENT_LIST_DIR}/overrides.cpp ${CMAKE_CURRENT_LIST_DIR}/menu_font.cpp
            ${CMAKE_CURRENT_LIST_DIR}/options_page.cpp)
