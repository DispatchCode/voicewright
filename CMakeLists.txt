# SPDX-License-Identifier: GPL-2.0-only
cmake_minimum_required(VERSION 3.18)
project(voicewright VERSION 1.10.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# --- Dependencies -------------------------------------------------------------
include(FetchContent)

# The audio module of raylib is not used: it would compile miniaudio twice.
set(CUSTOMIZE_BUILD ON CACHE BOOL "" FORCE)
set(SUPPORT_MODULE_RAUDIO OFF CACHE BOOL "" FORCE)
FetchContent_Declare(raylib
    GIT_REPOSITORY https://github.com/raysan5/raylib.git
    GIT_TAG 5.5
    GIT_SHALLOW TRUE)
FetchContent_Declare(miniaudio
    GIT_REPOSITORY https://github.com/mackron/miniaudio.git
    GIT_TAG 0.11.26
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR header-only) # skips its build scripts: only the header is needed
FetchContent_MakeAvailable(raylib miniaudio)

find_package(Threads REQUIRED)

# --- Options for the targets below, not for the dependencies --------------------
if(MSVC)
    add_compile_options(/W4 /utf-8)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
    add_compile_options("$<$<COMPILE_LANGUAGE:C>:-Wall;-Wextra;-Wpedantic;-Wshadow;-Wconversion>")
endif()
if(MINGW)
    add_link_options(-static)
endif()

# --- Analysis core: no external dependencies ----------------------------------
add_library(voice_core STATIC
    src/analyzer.c src/drift.c src/dsp.c src/history.c src/layout.c src/profile.c
    src/reference.c src/resonance.c src/session.c)
target_include_directories(voice_core PUBLIC src)
if(NOT WIN32)
    target_link_libraries(voice_core PUBLIC m)
endif()

# --- Audio input --------------------------------------------------------------
add_library(voice_audio STATIC src/audio.c src/miniaudio_impl.c)
target_include_directories(voice_audio SYSTEM PRIVATE ${miniaudio_SOURCE_DIR})
# MA_NO_NULL avoids a fake device when no microphone exists.
target_compile_definitions(voice_audio PRIVATE
    MA_NO_NULL MA_NO_ENCODING MA_NO_GENERATION MA_NO_ENGINE MA_NO_NODE_GRAPH
    MA_NO_RESOURCE_MANAGER)
target_link_libraries(voice_audio PUBLIC voice_core PRIVATE Threads::Threads ${CMAKE_DL_LIBS})

# --- Optional voice model: the code is always built, the data is downloaded on request
add_library(voice_model STATIC
    src/model/fbank.c src/model/platform.c src/model/sha256.c src/model/voice_model.c
    src/model/voicenet.c)
target_include_directories(voice_model PUBLIC src)
target_link_libraries(voice_model PRIVATE Threads::Threads)
if(NOT WIN32)
    target_link_libraries(voice_model PUBLIC m)
endif()
if(NOT MSVC)
    # Lets the inner loop use fused multiply-add where the processor has it.
    set_source_files_properties(src/model/voicenet.c PROPERTIES COMPILE_OPTIONS -ffp-contract=fast)
endif()
if(MINGW)
    # GCC does not align the stack for AVX on Windows (bug 54412).
    set_property(SOURCE src/model/voicenet.c APPEND PROPERTY
        COMPILE_OPTIONS -Wa,-muse-unaligned-vector-move)
endif()

# --- Programs, in ./bin -------------------------------------------------------
set(FONT_TTF ${CMAKE_CURRENT_SOURCE_DIR}/assets/DejaVuSans-subset.ttf)
set(FONT_C ${CMAKE_CURRENT_BINARY_DIR}/font_data.c)
set(EMBED_FILE ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFile.cmake)
add_custom_command(
    OUTPUT ${FONT_C}
    COMMAND ${CMAKE_COMMAND} -DINPUT=${FONT_TTF} -DOUTPUT=${FONT_C} -DSYMBOL=font_data
            -P ${EMBED_FILE}
    DEPENDS ${FONT_TTF} ${EMBED_FILE}
    VERBATIM)

if(MINGW)
    set(MANIFEST windows/voicewright.rc)
elseif(MSVC)
    set(MANIFEST windows/voicewright.manifest)
endif()

add_executable(voicewright WIN32
    src/draw.c src/main.c src/model_tab.c src/panel.c src/plots.c src/trend.c src/ui.c ${FONT_C} ${MANIFEST})
target_link_libraries(voicewright PRIVATE voice_audio voice_model raylib)
if(MSVC)
    target_link_options(voicewright PRIVATE /ENTRY:mainCRTStartup)
endif()

add_executable(voicewright-csv tools/analyze_file.c ${MANIFEST})
target_link_libraries(voicewright-csv PRIVATE voice_audio)

# The empty expression keeps Visual Studio and Xcode from adding a Release folder.
set_target_properties(voicewright voicewright-csv PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/bin$<0:>)

# --- Tests --------------------------------------------------------------------
enable_testing()
foreach(test test_dsp test_session)
    add_executable(${test} tests/${test}.c)
    target_link_libraries(${test} PRIVATE voice_core)
    add_test(NAME ${test} COMMAND ${test})
endforeach()
add_executable(test_model tests/test_model.c)
target_link_libraries(test_model PRIVATE voice_model)
add_test(NAME test_model COMMAND test_model)
