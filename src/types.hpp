/*
 * Define las estructuras de datos principales para la configuracion del detector,
 * los resultados del analisis de audio y el reporte final de sincronizacion.
 */

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace vaa {

struct DetectorConfig {
    double threshold_dbfs = -35.0;
    double confirm_ms = 40.0;
    double rms_window_ms = 10.0;
    double hop_ms = 1.0;
    bool enable_dc_filter = true;
    bool backtrack_to_sample = true;
    bool full_scan = false;
    bool verbose = false;
};

struct AudioStartResult {
    std::filesystem::path file_path;
    std::string filename;

    bool ok = false;
    std::string error_message;

    bool onset_detected = false;
    double onset_ms = 0.0;
    double onset_seconds = 0.0;

    int sample_rate = 0;
    int channels = 0;
    std::string audio_codec;
    double duration_seconds = 0.0;
    std::optional<double> video_fps;

    double noise_floor_rms_dbfs = -120.0;
    double noise_floor_peak_dbfs = -120.0;
    double post_onset_rms_dbfs = -120.0;
    double analyzed_peak_dbfs = -120.0;
};

struct SyncEntry {
    AudioStartResult audio;

    double timeline_offset_ms = 0.0;
    double timeline_offset_seconds = 0.0;

    double place_at_timeline_ms = 0.0;
    double trim_clip_head_ms = 0.0;

    std::optional<double> offset_frames;
    std::optional<double> reference_fps;

    std::string editor_instruction;
};

struct SyncReport {
    std::string generated_at_iso;
    std::filesystem::path input_root;
    std::filesystem::path output_dir;
    DetectorConfig config;

    AudioStartResult primary;
    std::vector<SyncEntry> secondaries;
};

}
