cmake_minimum_required(VERSION 3.22.1)
project(DARKLAND VERSION 0.4.2 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(DARKLAND_BUILD_CLI "Build the standalone DARKLAND CLI executable" ON)
option(DARKLAND_BUILD_TESTS "Build DARKLAND native tests" ON)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
add_compile_definitions($<$<COMPILE_LANGUAGE:C>:_POSIX_C_SOURCE=200809L>)

add_library(darkland_core STATIC
    src/core/shell.c
    src/core/repl.c
    src/builtins/undo.c
    src/editor/nanico_entry.cpp
    src/parser/lexer.c
    src/parser/parser.c
    src/executor/process.c
    src/builtins/builtins.c
)
set_target_properties(darkland_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(darkland_core PUBLIC include)
target_compile_options(darkland_core PRIVATE "$<$<COMPILE_LANGUAGE:C>:-Wall;-Wextra;-Wpedantic;-Wconversion;-Wshadow;-Wstrict-prototypes>")

if(DARKLAND_BUILD_CLI)
    add_executable(darkland-cli src/main.c)
    target_link_libraries(darkland-cli PRIVATE darkland_core)
    target_compile_options(darkland-cli PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
endif()

if(ANDROID)
    add_library(darkland SHARED src/platform/android/jni_bridge.c)
    target_link_libraries(darkland PRIVATE darkland_core)
    target_compile_options(darkland PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
endif()

include(CTest)
if(BUILD_TESTING AND DARKLAND_BUILD_TESTS AND NOT ANDROID)
    add_executable(test_parser tests/test_parser.c)
    target_link_libraries(test_parser PRIVATE darkland_core)
    add_test(NAME parser COMMAND test_parser)
    add_executable(test_shell tests/test_shell.c)
    target_link_libraries(test_shell PRIVATE darkland_core)
    add_test(NAME shell COMMAND test_shell)
endif()
