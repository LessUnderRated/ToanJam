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

juce_add_gui_app(ToanJam
    PRODUCT_NAME "ToanJam"
    COMPANY_NAME "ToanJam"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/ToanJam.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/ToanJam.png"
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

juce_generate_juce_header(ToanJam)

file(GLOB_RECURSE TOANJAM_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h")
target_sources(ToanJam PRIVATE ${TOANJAM_SOURCES})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/src" PREFIX "src" FILES ${TOANJAM_SOURCES})

juce_add_binary_data(ToanJamAssets
    HEADER_NAME BinaryData.h
    NAMESPACE BinaryData
    SOURCES
        third_party/ww2ogg/packed_codebooks_aoTuV_603.bin)

target_include_directories(ToanJam
    PRIVATE
        src
        "${TOANJAM_JUCE_DIR}/modules/juce_core/zip/zlib")

target_compile_definitions(ToanJam
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:ToanJam,JUCE_PRODUCT_NAME>"
        JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:ToanJam,JUCE_VERSION>"
        JUCE_USE_OGGVORBIS=1)

target_link_libraries(ToanJam
    PRIVATE
        ToanJamAssets
        juce::juce_gui_extra
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_opengl
        juce::juce_dsp
        juce::juce_cryptography
        bcrypt
        dwmapi
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

add_custom_command(TARGET ToanJam POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/ToanJam.ico"
        "$<TARGET_FILE_DIR:ToanJam>/ToanJam.ico"
    COMMENT "Copy ToanJam.ico next to the executable for .psarc file icons")
