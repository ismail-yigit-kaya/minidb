cmake_minimum_required(VERSION 3.20)
project(MiniDB CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()
option(MINIDB_SANITIZE "Bellek ve tanımsız davranış denetimi (GCC/Clang)" OFF)

if(MSVC)
  add_compile_options(/W4 /utf-8 /permissive-)
else()
  add_compile_options(-Wall -Wextra)
  if(MINIDB_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -g)
    add_link_options(-fsanitize=address,undefined)
  endif()
endif()

add_library(minidb_core STATIC
  src/btree.cpp src/database.cpp src/encoding.cpp src/expression.cpp src/file.cpp src/lexer.cpp
  src/pager.cpp src/parser.cpp src/planner.cpp src/splitter.cpp src/value.cpp src/wal.cpp)
target_include_directories(minidb_core PUBLIC src)

add_executable(minidb src/main.cpp src/console.cpp)
target_link_libraries(minidb PRIVATE minidb_core)

add_executable(minidb_bench bench/bench.cpp)
target_link_libraries(minidb_bench PRIVATE minidb_core)

enable_testing()
add_executable(minidb_tests tests/test_main.cpp tests/sql_test.cpp tests/storage_test.cpp
  tests/database_test.cpp tests/crash_test.cpp)
target_include_directories(minidb_tests SYSTEM PRIVATE third_party)
target_link_libraries(minidb_tests PRIVATE minidb_core)
foreach(file sql storage database crash)
  add_test(NAME ${file} COMMAND minidb_tests --source-file=*${file}_test.cpp)
endforeach()

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME kabuk COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/shell_test.py $<TARGET_FILE:minidb>)
  add_test(NAME surec_oldurme COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/crash_demo.py
           $<TARGET_FILE:minidb> --rounds 5)
endif()
