cmake_minimum_required(VERSION 3.16)
project(ultra_ucl VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(ucl STATIC
  src/api.cpp
  src/backend_selector.cpp
  src/features.cpp
  src/gpu_probe.cpp
  src/os_discovery.cpp
  src/report.cpp
)
target_include_directories(ucl PUBLIC include PRIVATE src)

if(WIN32)
  target_link_libraries(ucl PUBLIC d3d12 d3d11 dxgi)
  target_compile_definitions(ucl PRIVATE _WIN32_WINNT=0x0A00)  # Windows 10
  target_compile_definitions(ucl PUBLIC UCL_MIN_WIN32_WINNT=0x0A00)
elseif(ANDROID)
  target_link_libraries(ucl PRIVATE dl log)
  target_compile_definitions(ucl PRIVATE UCL_ANDROID_MIN_SDK=29)
elseif(APPLE)
  target_link_libraries(ucl PRIVATE dl objc)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "MSV deployment target")
else()
  target_link_libraries(ucl PRIVATE dl)
  # MSV guard: glibc 2.31 (Ubuntu 20.04). Enforced in CI by tools/check-symbol-footprint.sh.
endif()

option(UCL_ENABLE_WEBGPU "Compile Dawn/WebGPU path" ON)
option(UCL_ENABLE_WASM_THREADS "Compile Wasm threads path" ON)
if(NOT UCL_ENABLE_WEBGPU)
  target_compile_definitions(ucl PUBLIC UCL_ENABLE_WEBGPU=0)
endif()
if(NOT UCL_ENABLE_WASM_THREADS)
  target_compile_definitions(ucl PUBLIC UCL_ENABLE_WASM_THREADS=0)
endif()

add_executable(ucl_tests tests/ucl_tests.cpp)
target_link_libraries(ucl_tests PRIVATE ucl)
enable_testing()
add_test(NAME ucl_tests COMMAND ucl_tests)
