/*
 * Declaracion del analizador de audio basado en las librerias de FFmpeg
 * (libavformat, libavcodec y libswresample) para detectar el inicio de audio en videos.
 */

#pragma once

#include "types.hpp"

#include <filesystem>
#include <string>

namespace vaa {

class FFmpegAudioAnalyzer {
public:
    static AudioStartResult analyze_file(const std::filesystem::path& file_path,
                                         const DetectorConfig& config);

    static std::string ffmpeg_version_string();
};

}
