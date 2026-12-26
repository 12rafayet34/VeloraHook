cmake_minimum_required(VERSION 3.22)
project(velorahook CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(velorahook SHARED main.cpp)

target_include_directories(velorahook PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(velorahook PRIVATE -O2 -Wall)
target_link_libraries(velorahook PRIVATE log)
