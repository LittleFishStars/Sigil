cmake_minimum_required(VERSION 3.16)
project(sigil_cpp CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)
find_library(ANTLR4_RUNTIME antlr4-runtime REQUIRED)
find_path(ANTLR4_INCLUDE NAMES antlr4-runtime.h PATH_SUFFIXES antlr4-runtime REQUIRED)

file(GLOB PARSER_SRC ${CMAKE_CURRENT_SOURCE_DIR}/parser/*.cpp)
file(GLOB RUNTIME_SRC ${CMAKE_CURRENT_SOURCE_DIR}/runtime/*.cpp)

add_executable(sigil-cpp main.cpp ${PARSER_SRC} ${RUNTIME_SRC})
target_include_directories(sigil-cpp PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/parser ${ANTLR4_INCLUDE})
target_link_libraries(sigil-cpp PRIVATE ${ANTLR4_RUNTIME} Threads::Threads)
