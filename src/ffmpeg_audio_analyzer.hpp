#pragma once

#include "types.hpp"

#include <filesystem>
#include <string>

namespace vaa {

// Decodes audio from any FFmpeg-supported video/audio file using libavformat,
// libavcodec, and libswresample, and detects the exact start of musical audio.
class FFmpegAudioAnalyzer {
public:
    static AudioStartResult analyze_file(const std::filesystem::path& file_path,
                                         const DetectorConfig& config);

    static std::string ffmpeg_version_string();
};

} // namespace vaa
