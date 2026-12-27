cmake_minimum_required(VERSION 3.20)
project(adlconvert VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Nuked OPL3 (LGPL 2.1 or later) renders on the host only; nothing from it goes into the
# target playback code.
add_library(nuked_opl3 STATIC third_party/nuked-opl3/opl3.c)
target_include_directories(nuked_opl3 PUBLIC third_party/nuked-opl3)

add_library(adl STATIC src/stream.c src/import.c src/render.c src/wav.c src/gtl.c src/ailopl.c
    src/xmidi.c src/export.c)
target_include_directories(adl PUBLIC src)
target_link_libraries(adl PUBLIC nuked_opl3 m)
target_compile_options(adl PRIVATE -Wall -Wextra)

add_executable(adlconvert src/main.c)
target_link_libraries(adlconvert PRIVATE adl)
target_compile_options(adlconvert PRIVATE -Wall -Wextra)

enable_testing()
add_executable(core_test tests/core_test.c)
target_link_libraries(core_test PRIVATE adl)
target_compile_options(core_test PRIVATE -Wall -Wextra)
add_test(NAME core COMMAND core_test)

add_executable(xmidi_test tests/xmidi_test.c)
target_link_libraries(xmidi_test PRIVATE adl)
target_compile_options(xmidi_test PRIVATE -Wall -Wextra)
add_test(NAME xmidi COMMAND xmidi_test)

add_executable(export_test tests/export_test.c)
target_link_libraries(export_test PRIVATE adl)
target_compile_options(export_test PRIVATE -Wall -Wextra)
add_test(NAME export COMMAND export_test)
