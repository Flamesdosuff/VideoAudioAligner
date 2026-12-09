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
# Modulo CMake multiplataforma que localiza encabezados, librerias y DLLs de FFmpeg
# (libavformat, libavcodec, libswresample y libavutil) y expone el target FFmpeg::FFmpeg.

include(FindPackageHandleStandardArgs)

set(_ffmpeg_hints "")
if(DEFINED FFMPEG_ROOT AND NOT "${FFMPEG_ROOT}" STREQUAL "")
    list(APPEND _ffmpeg_hints "${FFMPEG_ROOT}")
endif()
if(DEFINED ENV{FFMPEG_ROOT} AND NOT "$ENV{FFMPEG_ROOT}" STREQUAL "")
    list(APPEND _ffmpeg_hints "$ENV{FFMPEG_ROOT}")
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/third_party/ffmpeg")
    list(APPEND _ffmpeg_hints "${CMAKE_SOURCE_DIR}/third_party/ffmpeg")
endif()

set(_ffmpeg_paths
    "C:/ffmpeg"
    "C:/Program Files/ffmpeg"
    "/opt/homebrew"
    "/opt/homebrew/opt/ffmpeg"
    "/usr/local"
    "/usr/local/opt/ffmpeg"
    "/usr"
)

if(NOT WIN32)
    find_package(PkgConfig QUIET)
    if(PKG_CONFIG_FOUND)
        pkg_check_modules(_PC_FFMPEG QUIET libavformat libavcodec libswresample libavutil)
        if(_PC_FFMPEG_FOUND)
            list(APPEND _ffmpeg_hints ${_PC_FFMPEG_PREFIX})
        endif()
    endif()
endif()

find_path(FFMPEG_INCLUDE_DIR
    NAMES libavformat/avformat.h
    HINTS ${_ffmpeg_hints} ${_PC_FFMPEG_INCLUDE_DIRS}
    PATHS ${_ffmpeg_paths}
    PATH_SUFFIXES include
)

set(_ffmpeg_components avformat avcodec swresample avutil)
set(_ffmpeg_libs "")
set(_ffmpeg_all_found TRUE)

foreach(_comp IN LISTS _ffmpeg_components)
    string(TOUPPER "${_comp}" _comp_upper)
    find_library(FFMPEG_${_comp_upper}_LIBRARY
        NAMES ${_comp} lib${_comp}
        HINTS ${_ffmpeg_hints} ${_PC_FFMPEG_LIBRARY_DIRS}
        PATHS ${_ffmpeg_paths}
        PATH_SUFFIXES lib lib64 lib/x64
    )
    if(FFMPEG_${_comp_upper}_LIBRARY)
        list(APPEND _ffmpeg_libs "${FFMPEG_${_comp_upper}_LIBRARY}")
    else()
        set(_ffmpeg_all_found FALSE)
    endif()
endforeach()

set(FFMPEG_RUNTIME_DLLS "")
if(WIN32 AND FFMPEG_AVFORMAT_LIBRARY)
    get_filename_component(_ffmpeg_lib_dir "${FFMPEG_AVFORMAT_LIBRARY}" DIRECTORY)
    get_filename_component(_ffmpeg_root_dir "${_ffmpeg_lib_dir}" DIRECTORY)
    if(EXISTS "${_ffmpeg_root_dir}/bin")
        file(GLOB _candidate_dlls
            "${_ffmpeg_root_dir}/bin/avformat*.dll"
            "${_ffmpeg_root_dir}/bin/avcodec*.dll"
            "${_ffmpeg_root_dir}/bin/swresample*.dll"
            "${_ffmpeg_root_dir}/bin/avutil*.dll"
            "${_ffmpeg_root_dir}/bin/swscale*.dll"
        )
        list(APPEND FFMPEG_RUNTIME_DLLS ${_candidate_dlls})
    endif()
endif()

string(CONCAT _ffmpeg_fail_msg
    "Could NOT find FFmpeg (libavformat, libavcodec, libswresample, libavutil).\n"
    "  Windows: Run 'powershell -ExecutionPolicy Bypass -File scripts/setup_ffmpeg_windows.ps1'\n"
    "           or pass -DFFMPEG_ROOT=C:/path/to/ffmpeg (or use the windows-vcpkg preset).\n"
    "  macOS:   Run 'brew install ffmpeg'\n"
    "  Linux:   Run 'sudo apt install libavformat-dev libavcodec-dev libswresample-dev libavutil-dev pkg-config'"
)

find_package_handle_standard_args(FFmpeg
    REQUIRED_VARS
        FFMPEG_INCLUDE_DIR
        FFMPEG_AVFORMAT_LIBRARY
        FFMPEG_AVCODEC_LIBRARY
        FFMPEG_SWRESAMPLE_LIBRARY
        FFMPEG_AVUTIL_LIBRARY
    FAIL_MESSAGE "${_ffmpeg_fail_msg}"
)

if(FFmpeg_FOUND AND NOT TARGET FFmpeg::FFmpeg)
    add_library(FFmpeg::FFmpeg INTERFACE IMPORTED)
    set_target_properties(FFmpeg::FFmpeg PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}"
        INTERFACE_LINK_LIBRARIES "${_ffmpeg_libs}"
    )
    if(NOT WIN32 AND _PC_FFMPEG_LDFLAGS_OTHER)
        set_property(TARGET FFmpeg::FFmpeg APPEND PROPERTY
            INTERFACE_LINK_OPTIONS "${_PC_FFMPEG_LDFLAGS_OTHER}")
    endif()
endif()
