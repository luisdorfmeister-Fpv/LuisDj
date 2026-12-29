cmake_minimum_required(VERSION 3.22)
project(LuisDJ VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.15 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_gui_app(LuisDJ PRODUCT_NAME "LuisDJ" ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png")
juce_add_binary_data(LuisDJAssets SOURCES assets/icon.png assets/logo.png assets/cover.png)
target_sources(LuisDJ PRIVATE Source/Main.cpp)
target_compile_definitions(LuisDJ PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_ASIO=1 JUCE_USE_MP3AUDIOFORMAT=1)
target_link_libraries(LuisDJ PRIVATE LuisDJAssets juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)

juce_add_console_app(LuisDJTests)
target_sources(LuisDJTests PRIVATE tests/test.cpp)
target_compile_definitions(LuisDJTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(LuisDJTests PRIVATE juce::juce_audio_formats juce::juce_audio_devices juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags)
