cmake_minimum_required(VERSION 3.22.1)
project(nexus_native LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(nexus_native SHARED nexus_jni_bridge.cpp)

find_library(log-lib log)
find_library(android-lib android)

target_compile_options(nexus_native PRIVATE -Wall -Wextra -O2)
target_link_libraries(nexus_native ${log-lib} ${android-lib})
