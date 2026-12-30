cmake_minimum_required(VERSION 3.22)
project(je8086_aap LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)


# aap-core's prefab test target links -lrt, which bionic does not have (the
# functions live in libc). Provide an empty stub archive so the link succeeds.
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/stubs)
execute_process(COMMAND ${CMAKE_AR} rcs ${CMAKE_BINARY_DIR}/stubs/librt.a)
link_directories(${CMAKE_BINARY_DIR}/stubs)

find_package(androidaudioplugin REQUIRED CONFIG)

# Reuse the repository engine + vendored gearmulator targets. Tests and the
# MPC wrapper are disabled/guarded in the root CMakeLists for this build.
set(JE8086_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../../.. ${CMAKE_BINARY_DIR}/je8086-engine)

add_library(je8086-aap SHARED je8086_aap.cpp)
target_include_directories(je8086-aap PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../../../src/dsp
    ${CMAKE_CURRENT_SOURCE_DIR}/shim)
target_link_libraries(je8086-aap PRIVATE
    je8086_dsp
    androidaudioplugin::androidaudioplugin
    android
    log)
