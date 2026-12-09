# Configuracion principal de compilacion CMake en C++20: enlaza FFmpeg, compila el ejecutable,
# copia automaticamente las DLLs en Windows y registra las pruebas unitarias con CTest.

cmake_minimum_required(VERSION 3.20)

project(AVACOC
    VERSION 1.0.0
    DESCRIPTION "Exact audio start detector and timeline sync calculator for musical videos"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

option(AVACOC_BUILD_TESTS "Build unit tests for onset detection and sync calculation" ON)

find_package(FFmpeg REQUIRED)

add_library(avacoc_core STATIC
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
target_include_directories(avacoc_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

add_executable(AVACOC
    src/main.cpp
    src/ffmpeg_audio_analyzer.hpp
    src/ffmpeg_audio_analyzer.cpp
)
target_link_libraries(AVACOC PRIVATE avacoc_core FFmpeg::FFmpeg)

foreach(_tgt avacoc_core AVACOC)
    if(MSVC)
        target_compile_options(${_tgt} PRIVATE /W4 /utf-8 /permissive-)
        target_compile_definitions(${_tgt} PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    else()
        target_compile_options(${_tgt} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()

set_target_properties(AVACOC PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
)
set_property(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" PROPERTY VS_STARTUP_PROJECT AVACOC)

if(WIN32 AND FFMPEG_RUNTIME_DLLS)
    foreach(_dll IN LISTS FFMPEG_RUNTIME_DLLS)
        add_custom_command(TARGET AVACOC POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${_dll}"
                "$<TARGET_FILE_DIR:AVACOC>"
            COMMENT "Copying FFmpeg runtime DLL: ${_dll}"
        )
    endforeach()
endif()

if(AVACOC_BUILD_TESTS)
    enable_testing()
    add_executable(AVACOCTests tests/unit_tests.cpp)
    target_link_libraries(AVACOCTests PRIVATE avacoc_core)
    if(MSVC)
        target_compile_options(AVACOCTests PRIVATE /W4 /utf-8 /permissive-)
        target_compile_definitions(AVACOCTests PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    else()
        target_compile_options(AVACOCTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME UnitTests COMMAND AVACOCTests)
endif()
