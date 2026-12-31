cmake_minimum_required(VERSION 3.20)
project(podcast C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_C_FLAGS_RELEASE "-O2")
add_compile_options(-ffunction-sections -fdata-sections)
option(SANITIZE "Stop at memory errors (PC only)" OFF)

add_library(sqlite STATIC third_party/sqlite/sqlite3.c)
target_include_directories(sqlite PUBLIC third_party/sqlite)
target_compile_definitions(sqlite PRIVATE SQLITE_THREADSAFE=0 SQLITE_OMIT_WAL SQLITE_OMIT_LOAD_EXTENSION
    SQLITE_DEFAULT_MEMSTATUS=0 SQLITE_TEMP_STORE=3 SQLITE_OMIT_DEPRECATED SQLITE_MAX_EXPR_DEPTH=0)
if(NINTENDO_3DS)
    target_compile_definitions(sqlite PRIVATE SQLITE_OS_OTHER=1) # the console's file access comes with the app
endif()
target_compile_options(sqlite PRIVATE -w)

if(SANITIZE) # everything below, not SQLite: it is well tested and slow to build this way
    add_compile_options(-g -fsanitize=address,undefined -fno-sanitize-recover=all)
    add_link_options(-fsanitize=address,undefined)
endif()

# One library for each module. What a module may use is listed here and in tests/check_layers.py.
function(module name)
    file(GLOB files CONFIGURE_DEPENDS src/${name}/*.c)
    add_library(${name} STATIC ${files})
    target_compile_options(${name} PRIVATE -Wall -Wextra)
    target_link_libraries(${name} PUBLIC ${ARGN})
endfunction()
module(model)
module(parser model)
module(storage model sqlite)

if(NOT NINTENDO_3DS)
    add_executable(core_test tests/core_test.c)
    target_compile_options(core_test PRIVATE -Wall)
    target_link_libraries(core_test parser storage m)
    add_executable(feed_dump tests/feed_dump.c)
    target_link_libraries(feed_dump parser)
endif()
