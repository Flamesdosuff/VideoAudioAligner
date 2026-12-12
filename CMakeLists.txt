# AVAOC (Aligner Video Audio and Other Cases) - Exact audio start detector and timeline synchronizer for musical videos and OpenShot (.osp).
# Copyright (C) 2026  Diego Teren Lara Montero (Flamesdostuff)
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU Affero General Public License as published
# by the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU Affero General Public License for more details.
#
# You should have received a copy of the GNU Affero General Public License
# along with this program.  If not, see <https://www.gnu.org/licenses/>.
#
# Configuracion principal de compilacion CMake en C++20: enlaza FFmpeg, compila el ejecutable,
# copia automaticamente las DLLs en Windows y registra las pruebas unitarias con CTest.

cmake_minimum_required(VERSION 3.20)

project(AVAOC
    VERSION 1.0.0
    DESCRIPTION "Exact audio start detector and timeline sync calculator for musical videos"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

option(AVAOC_BUILD_TESTS "Build unit tests for onset detection and sync calculation" ON)

find_package(FFmpeg REQUIRED)

add_library(avaoc_core STATIC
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
    src/openshot_common.hpp
    src/openshot_common.cpp
    src/openshot_sync.hpp
    src/openshot_sync.cpp
    src/openshot_ordenar.hpp
    src/openshot_ordenar.cpp
)
target_include_directories(avaoc_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

add_executable(AVAOC
    src/main.cpp
    src/cli_options.hpp
    src/cli_options.cpp
    src/console_ui.hpp
    src/console_ui.cpp
    src/mode_align.hpp
    src/mode_align.cpp
    src/mode_ordenar.hpp
    src/mode_ordenar.cpp
    src/ffmpeg_audio_analyzer.hpp
    src/ffmpeg_audio_analyzer.cpp
    src/media_probe.hpp
    src/media_probe.cpp
)
target_link_libraries(AVAOC PRIVATE avaoc_core FFmpeg::FFmpeg)

foreach(_tgt avaoc_core AVAOC)
    if(MSVC)
        target_compile_options(${_tgt} PRIVATE /W4 /utf-8 /permissive-)
        target_compile_definitions(${_tgt} PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    else()
        target_compile_options(${_tgt} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()

set_target_properties(AVAOC PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
)
set_property(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" PROPERTY VS_STARTUP_PROJECT AVAOC)

if(WIN32 AND FFMPEG_RUNTIME_DLLS)
    foreach(_dll IN LISTS FFMPEG_RUNTIME_DLLS)
        add_custom_command(TARGET AVAOC POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${_dll}"
                "$<TARGET_FILE_DIR:AVAOC>"
            COMMENT "Copying FFmpeg runtime DLL: ${_dll}"
        )
    endforeach()
endif()

if(AVAOC_BUILD_TESTS)
    enable_testing()
    add_executable(AVAOCTests tests/unit_tests.cpp)
    target_link_libraries(AVAOCTests PRIVATE avaoc_core)
    if(MSVC)
        target_compile_options(AVAOCTests PRIVATE /W4 /utf-8 /permissive-)
        target_compile_definitions(AVAOCTests PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    else()
        target_compile_options(AVAOCTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME UnitTests COMMAND AVAOCTests)
endif()
