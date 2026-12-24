cmake_minimum_required(VERSION 3.20)
project(NexusNativeWindows VERSION 3.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(NexusNative WIN32 NexusWinHost.cpp)

target_compile_definitions(NexusNative PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
if(MSVC)
  target_compile_options(NexusNative PRIVATE /utf-8 /W4 /permissive- /EHsc)
elseif(MINGW)
  target_compile_options(NexusNative PRIVATE -O2 -Wall -Wextra -municode)
  target_link_options(NexusNative PRIVATE -mwindows -municode -static -static-libgcc -static-libstdc++)
endif()

target_link_libraries(NexusNative PRIVATE
  shell32
  ole32
  shlwapi
  user32
  gdi32
  advapi32
  ws2_32
)
