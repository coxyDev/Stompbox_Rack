cmake_minimum_required(VERSION 3.22)
project(StompboxRack VERSION 0.5.0 LANGUAGES C CXX)

# Link the Visual C++ runtime into the binaries, so other PCs need nothing extra.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Point this at any JUCE 7 checkout. The default reuses the copy inside ../sonobus.
set(JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../sonobus/deps/juce" CACHE PATH "JUCE source folder")
if(NOT EXISTS "${JUCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "JUCE not found in ${JUCE_DIR}. Pass -DJUCE_DIR=<folder>.")
endif()
add_subdirectory("${JUCE_DIR}" JUCE EXCLUDE_FROM_ALL)

# Neural Amp Modeler engine (MIT) and Eigen (MPL-2.0), see third_party/.
set(NAM_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/NeuralAmpModelerCore")
set(EIGEN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/eigen")
if(NOT EXISTS "${NAM_DIR}/NAM/get_dsp.h" OR NOT EXISTS "${EIGEN_DIR}/Eigen/Dense")
    message(FATAL_ERROR "third_party is incomplete. See README.md.")
endif()

# Microsoft Edge WebView2 SDK, for the built-in TONE3000 browser.
set(WEBVIEW2_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2/build/native")
if(NOT EXISTS "${WEBVIEW2_DIR}/include/WebView2.h")
    message(FATAL_ERROR "third_party/webview2 is missing. See README.md.")
endif()

file(GLOB NAM_SOURCES "${NAM_DIR}/NAM/*.cpp" "${NAM_DIR}/NAM/wavenet/*.cpp")
# An object library, so the model types that register themselves are never dropped.
add_library(namcore OBJECT ${NAM_SOURCES})
set(NAM_INCLUDES "${NAM_DIR}" "${NAM_DIR}/Dependencies/nlohmann" "${EIGEN_DIR}")
set(NAM_DEFINES NAM_SAMPLE_FLOAT NOMINMAX WIN32_LEAN_AND_MEAN)
target_include_directories(namcore SYSTEM PRIVATE ${NAM_INCLUDES})
target_compile_definitions(namcore PRIVATE ${NAM_DEFINES})
set_target_properties(namcore PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(namcore PRIVATE /w /bigobj /utf-8)
endif()

juce_add_plugin(StompboxRack
    COMPANY_NAME "Stompbox"
    PLUGIN_MANUFACTURER_CODE Stmp
    PLUGIN_CODE Sbr1
    FORMATS VST3 Standalone
    PRODUCT_NAME "Stompbox Rack"
    VST3_CATEGORIES Fx Distortion Delay Reverb
    NEEDS_MIDI_INPUT TRUE
    MICROPHONE_PERMISSION_ENABLED TRUE)

target_sources(StompboxRack PRIVATE plugin/Plugin.cpp)
target_include_directories(StompboxRack SYSTEM PUBLIC ${NAM_INCLUDES} "${WEBVIEW2_DIR}/include")

target_compile_definitions(StompboxRack PUBLIC
    ${NAM_DEFINES}
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

# Steinberg's ASIO SDK, for low-latency audio in the standalone app.
set(ASIO_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../sonobus/ASIO-SDK_2.3.4_2025-10-15/ASIOSDK" CACHE PATH "ASIO SDK folder")
if(EXISTS "${ASIO_SDK_DIR}/common/iasiodrv.h")
    target_compile_definitions(StompboxRack PUBLIC JUCE_ASIO=1)
    target_include_directories(StompboxRack SYSTEM PUBLIC "${ASIO_SDK_DIR}/common")
else()
    message(WARNING "ASIO SDK not found in ${ASIO_SDK_DIR}: building without ASIO.")
endif()

target_link_libraries(StompboxRack
    PRIVATE
        juce::juce_audio_utils
        juce::juce_cryptography
        juce::juce_dsp
        juce::juce_gui_extra
    PUBLIC
        "${WEBVIEW2_DIR}/x64/WebView2LoaderStatic.lib"
        version
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

foreach(format VST3 Standalone)
    target_link_libraries(StompboxRack_${format} PRIVATE namcore)
endforeach()

# Drives the board and the plugin without a DAW, and saves UI snapshots.
juce_add_console_app(PluginCheck)
target_sources(PluginCheck PRIVATE tests/plugin_check.cpp)
target_link_libraries(PluginCheck PRIVATE StompboxRack namcore
    juce::juce_gui_extra juce::juce_audio_utils juce::juce_cryptography juce::juce_dsp)
target_include_directories(PluginCheck PRIVATE $<TARGET_PROPERTY:StompboxRack,INCLUDE_DIRECTORIES>)
target_compile_definitions(PluginCheck PRIVATE $<TARGET_PROPERTY:StompboxRack,COMPILE_DEFINITIONS>
    JUCE_MODAL_LOOPS_PERMITTED=1)

# Loads the finished .vst3 from disk, like a DAW.
juce_add_console_app(HostCheck)
target_sources(HostCheck PRIVATE tests/host_check.cpp)
target_link_libraries(HostCheck PRIVATE juce::juce_audio_processors)
target_compile_definitions(HostCheck PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
