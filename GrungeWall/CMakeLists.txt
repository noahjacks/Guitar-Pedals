cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Oldest macOS supported")
project(GrungeWall VERSION 1.0.0 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJC OBJCXX)
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.7 GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

if(APPLE)
    set(FORMATS AU)
else()
    set(FORMATS VST3)
endif()

juce_add_plugin(GrungeWall
    COMPANY_NAME "Noah Jackson"
    BUNDLE_ID com.noahjackson.grungewall
    PLUGIN_MANUFACTURER_CODE Noah
    PLUGIN_CODE Grwl
    FORMATS ${FORMATS}
    PRODUCT_NAME "Grunge Wall"
    AU_MAIN_TYPE kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD ${APPLE})
target_sources(GrungeWall PRIVATE Source/Plugin.cpp)
target_compile_definitions(GrungeWall PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(GrungeWall PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)

option(WALL_TESTS "Build the test program" OFF)
if(WALL_TESTS)
    juce_add_console_app(WallTests)
    target_sources(WallTests PRIVATE Tests/Tests.cpp)
    target_compile_definitions(WallTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(WallTests PRIVATE GrungeWall juce::juce_audio_utils juce::juce_dsp)
endif()
