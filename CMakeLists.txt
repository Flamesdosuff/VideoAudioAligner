# Configuracion principal de compilacion CMake en C++20: enlaza FFmpeg, compila el ejecutable,
# copia automaticamente las DLLs en Windows y registra las pruebas unitarias con CTest.

cmake_minimum_required(VERSION 3.20)

project(VideoAudioAligner
    VERSION 1.0.0
    DESCRIPTION "Exact audio start detector and timeline sync calculator for musical videos"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

option(VAA_BUILD_TESTS "Build unit tests for onset detection and sync calculation" ON)

find_package(FFmpeg REQUIRED)

add_library(vaa_core STATIC
    src/types.hpp
    src/time_format.hpp
    src/audio_onset_detector.hpp
    src/audio_onset_detector.cpp
    src/sync_calculator.hpp
    src/sync_calculator.cpp
    src/report_writer.hpp
    src/report_writer.cpp
    src/json_value.hpp
    src/json_value.cpp
    src/openshot_project.hpp
    src/openshot_project.cpp
)
target_include_directories(vaa_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

add_executable(VideoAudioAligner
    src/main.cpp
    src/ffmpeg_audio_analyzer.hpp
    src/ffmpeg_audio_analyzer.cpp
)
target_link_libraries(VideoAudioAligner PRIVATE vaa_core FFmpeg::FFmpeg)

foreach(_tgt vaa_core VideoAudioAligner)
    if(MSVC)
        target_compile_options(${_tgt} PRIVATE /W4 /utf-8 /permissive-)
        target_compile_definitions(${_tgt} PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    else()
        target_compile_options(${_tgt} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()

set_target_properties(VideoAudioAligner PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
)
set_property(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" PROPERTY VS_STARTUP_PROJECT VideoAudioAligner)

if(WIN32 AND FFMPEG_RUNTIME_DLLS)
    foreach(_dll IN LISTS FFMPEG_RUNTIME_DLLS)
        add_custom_command(TARGET VideoAudioAligner POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${_dll}"
                "$<TARGET_FILE_DIR:VideoAudioAligner>"
            COMMENT "Copying FFmpeg runtime DLL: ${_dll}"
        )
    endforeach()
endif()

if(VAA_BUILD_TESTS)
    enable_testing()
    add_executable(VideoAudioAlignerTests tests/unit_tests.cpp)
    target_link_libraries(VideoAudioAlignerTests PRIVATE vaa_core)
    if(MSVC)
        target_compile_options(VideoAudioAlignerTests PRIVATE /W4 /utf-8 /permissive-)
        target_compile_definitions(VideoAudioAlignerTests PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    else()
        target_compile_options(VideoAudioAlignerTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME UnitTests COMMAND VideoAudioAlignerTests)
endif()
