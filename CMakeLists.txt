cmake_minimum_required(VERSION 3.22)

project(ToanJam VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Point TOANJAM_JUCE_DIR at a local JUCE checkout to skip the download.
set(TOANJAM_JUCE_DIR "" CACHE PATH "Existing JUCE checkout to build against")
if(NOT TOANJAM_JUCE_DIR AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/references/JUCE/CMakeLists.txt")
    set(TOANJAM_JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/references/JUCE")
endif()

if(TOANJAM_JUCE_DIR)
    add_subdirectory("${TOANJAM_JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 078b1cd6110e974698dbb4c7e5151d16b08dde9b)
    FetchContent_MakeAvailable(JUCE)
    set(TOANJAM_JUCE_DIR "${juce_SOURCE_DIR}")
endif()

option(TOANJAM_LTO "Link-time optimisation for release builds (slow to link)" OFF)
set(TOANJAM_COMPILE_JOBS "" CACHE STRING "Limit parallel compiler processes; empty uses every core")
if(MSVC)
    add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/MP${TOANJAM_COMPILE_JOBS}>")
endif()

juce_add_binary_data(ToanJamAssets
    HEADER_NAME BinaryData.h
    NAMESPACE BinaryData
    SOURCES
        third_party/bravura/Bravura.otf
        third_party/ww2ogg/packed_codebooks_aoTuV_603.bin)

# All app code except the entry point, so the app and the tests share one build of it.
file(GLOB_RECURSE TOANJAM_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h")
list(FILTER TOANJAM_SOURCES EXCLUDE REGEX "/src/app/Main\\.cpp$")

add_library(ToanJamCore STATIC ${TOANJAM_SOURCES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/src" PREFIX "src" FILES ${TOANJAM_SOURCES})

target_include_directories(ToanJamCore
    PUBLIC
        src
    PRIVATE
        "${TOANJAM_JUCE_DIR}/modules/juce_core/zip/zlib"
    INTERFACE
        $<TARGET_PROPERTY:ToanJamCore,INCLUDE_DIRECTORIES>)

target_compile_definitions(ToanJamCore
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_USE_OGGVORBIS=1
        JUCE_STANDALONE_APPLICATION=1
        _USE_MATH_DEFINES
    INTERFACE
        $<TARGET_PROPERTY:ToanJamCore,COMPILE_DEFINITIONS>)

target_link_libraries(ToanJamCore
    PRIVATE
        juce::juce_gui_extra
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_opengl
        juce::juce_dsp
        juce::juce_cryptography
    PUBLIC
        ToanJamAssets
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
if(TOANJAM_LTO)
    target_link_libraries(ToanJamCore PUBLIC juce::juce_recommended_lto_flags)
endif()
if(WIN32)
    target_link_libraries(ToanJamCore PUBLIC bcrypt dwmapi)
endif()

# JUCE's own module sources refuse to compile with its headers already included.
file(GLOB TOANJAM_JUCE_MODULE_SOURCES
    "${TOANJAM_JUCE_DIR}/modules/*/*.cpp" "${TOANJAM_JUCE_DIR}/modules/*/*.c")
set_source_files_properties(${TOANJAM_JUCE_MODULE_SOURCES} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_precompile_headers(ToanJamCore PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/src/JuceHeader.h>")

juce_add_gui_app(ToanJam
    PRODUCT_NAME "ToanJam"
    COMPANY_NAME "ToanJam"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/ToanJam.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/ToanJam.png"
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)
target_sources(ToanJam PRIVATE src/app/Main.cpp)
target_compile_definitions(ToanJam PRIVATE
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:ToanJam,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:ToanJam,JUCE_VERSION>")
target_link_libraries(ToanJam PRIVATE ToanJamCore)

add_custom_command(TARGET ToanJam POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/ToanJam.ico"
        "$<TARGET_FILE_DIR:ToanJam>/ToanJam.ico"
    COMMENT "Copy ToanJam.ico next to the executable for .psarc file icons")

option(TOANJAM_BUILD_TESTS "Build the unit tests" ON)
if(TOANJAM_BUILD_TESTS)
    enable_testing()
    juce_add_console_app(ToanJamTests PRODUCT_NAME "ToanJamTests")
    file(GLOB_RECURSE TOANJAM_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")
    target_sources(ToanJamTests PRIVATE ${TOANJAM_TEST_SOURCES})
    target_link_libraries(ToanJamTests PRIVATE ToanJamCore)
    add_test(NAME ToanJamTests COMMAND ToanJamTests)
endif()
