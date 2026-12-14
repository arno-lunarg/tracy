# Standalone project: nothing in the rest of the Tracy tree knows about this directory.
cmake_minimum_required(VERSION 3.23)

include(${CMAKE_CURRENT_LIST_DIR}/../cmake/version.cmake)

project(tracy-vulkan-layer LANGUAGES CXX VERSION ${TRACY_VERSION_STRING})

file(GENERATE OUTPUT .gitignore CONTENT "*")

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

find_package(Vulkan REQUIRED)

# The client has to be a shared library, so that every module of the process which is instrumented with Tracy
# (this layer, the validation layers...) feeds the same profiler. The options below change the client ABI and must be
# the same in all of these modules. They match what the validation layers use.
set(TRACY_STATIC OFF CACHE BOOL "" FORCE)
set(TRACY_ENABLE ON CACHE BOOL "" FORCE)
set(TRACY_MANUAL_LIFETIME ON CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/.. tracy EXCLUDE_FROM_ALL)

set(LAYER_NAME VkLayer_tracy_profiler)
set(LAYER_OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/layer/$<CONFIG>)

add_library(${LAYER_NAME} MODULE
    src/TracyVkIntercepts.cpp
    src/TracyVkIntercepts.hpp
    src/TracyVkLayer.cpp
)
target_compile_features(${LAYER_NAME} PRIVATE cxx_std_17)
target_compile_definitions(${LAYER_NAME} PRIVATE VK_NO_PROTOTYPES)
target_link_libraries(${LAYER_NAME} PRIVATE Vulkan::Headers TracyClient)
set_target_properties(${LAYER_NAME} PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    BUILD_RPATH "$ORIGIN"
)

if(WIN32)
    target_sources(${LAYER_NAME} PRIVATE ${LAYER_NAME}.def)
    set_target_properties(${LAYER_NAME} PROPERTIES PREFIX "")
endif()

# Keep the layer, its manifest and the client library side by side.
set_target_properties(${LAYER_NAME} TracyClient PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${LAYER_OUTPUT_DIR}
    LIBRARY_OUTPUT_DIRECTORY ${LAYER_OUTPUT_DIR}
)

if(WIN32)
    set(LAYER_LIBRARY_PATH ".\\\\${LAYER_NAME}.dll")
else()
    set(LAYER_LIBRARY_PATH "./${CMAKE_SHARED_MODULE_PREFIX}${LAYER_NAME}${CMAKE_SHARED_MODULE_SUFFIX}")
endif()
configure_file(${LAYER_NAME}.json.in ${LAYER_NAME}.json @ONLY)
file(GENERATE OUTPUT ${LAYER_OUTPUT_DIR}/${LAYER_NAME}.json INPUT ${CMAKE_CURRENT_BINARY_DIR}/${LAYER_NAME}.json)
