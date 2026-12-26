# Whole-plugin tests: engine (pitch, blend, choke, gate, voices), sample loading, state, stress + editor snapshots.
#   StSamplePluginTests [--state-compat] [--pictures] [--load] [--snapshot <dir>] [--video <dir>] [--usecases <dir> [scene ...]]
# Links the plugin's shared-code library, so it exercises the real processor.
juce_add_console_app(StSamplePluginTests PRODUCT_NAME "StSamplePluginTests")
target_sources(StSamplePluginTests PRIVATE PluginTests.cpp PictureTests.cpp UseCases.cpp StateCompat.cpp)
target_compile_features(StSamplePluginTests PRIVATE cxx_std_20)
target_link_libraries(StSamplePluginTests PRIVATE STSample)
target_include_directories(StSamplePluginTests PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../Source")
target_include_directories(StSamplePluginTests PRIVATE $<TARGET_PROPERTY:STSample,INCLUDE_DIRECTORIES>)
target_compile_definitions(StSamplePluginTests PRIVATE $<TARGET_PROPERTY:STSample,COMPILE_DEFINITIONS> $<TARGET_PROPERTY:STSample,INTERFACE_COMPILE_DEFINITIONS>)

# what the released version saved (see fixtures/README.md), embedded so the tool runs anywhere
file(GLOB STSAMPLE_STATE_FIXTURES CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/fixtures/*.gz" "${CMAKE_CURRENT_LIST_DIR}/fixtures/*.csv"
     "${CMAKE_CURRENT_LIST_DIR}/fixtures/*.xml")
juce_add_binary_data(StSampleStateFixtures HEADER_NAME "StateFixtures.h" NAMESPACE "StateFixtures" SOURCES ${STSAMPLE_STATE_FIXTURES})
target_link_libraries(StSamplePluginTests PRIVATE StSampleStateFixtures)
