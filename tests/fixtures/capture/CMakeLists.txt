# Writes the state fixtures with a RELEASED version of ST Sample (see ../README.md). Not part of the normal build.
#   cmake -S tests/fixtures/capture -B <dir> -G Ninja -DCMAKE_BUILD_TYPE=Release -DST_COPY_AFTER_BUILD=OFF
#         -DOLD_PLUGIN_DIR=<st-sample export> -DST_SHELL_DIR=<st-shell export> -DST_JUCE_DIR=<JUCE>
cmake_minimum_required(VERSION 3.24)
project(StSampleFixtureWriter VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
set(OLD_PLUGIN_DIR "" CACHE PATH "The released plug-in's source")
add_subdirectory("${OLD_PLUGIN_DIR}" plugin)

juce_add_console_app(WriteFixtures PRODUCT_NAME "WriteFixtures")
target_sources(WriteFixtures PRIVATE WriteFixtures.cpp)
target_compile_features(WriteFixtures PRIVATE cxx_std_20)
target_link_libraries(WriteFixtures PRIVATE STSample)
target_include_directories(WriteFixtures PRIVATE "${OLD_PLUGIN_DIR}/Source" "${CMAKE_CURRENT_LIST_DIR}/../.." $<TARGET_PROPERTY:STSample,INCLUDE_DIRECTORIES>)
target_compile_definitions(WriteFixtures PRIVATE $<TARGET_PROPERTY:STSample,COMPILE_DEFINITIONS> $<TARGET_PROPERTY:STSample,INTERFACE_COMPILE_DEFINITIONS>)
