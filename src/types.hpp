#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace vaa {

struct DetectorConfig {
    // Threshold in dBFS (e.g., -35.0 dBFS ~= 0.01778 linear amplitude).
    double threshold_dbfs = -35.0;

    // Minimum continuous duration (ms) above threshold to confirm real music
    // and reject isolated clicks, handling noise, or brief static pops.
    double confirm_ms = 40.0;

    // Short-time RMS window size in milliseconds.
    double rms_window_ms = 10.0;

    // Evaluation hop size in milliseconds for RMS thresholding.
    double hop_ms = 1.0;

    // High-pass DC-blocker filter (~10 Hz) to remove DC bias / subsonic rumble.
    bool enable_dc_filter = true;

    // After confirmation, backtrack inside the leading attack window to the exact
    // sample crossing the threshold for millisecond / sub-millisecond accuracy.
    bool backtrack_to_sample = true;

    // If true, decode the entire audio stream instead of stopping right after onset confirmation.
    bool full_scan = false;

    // Print FFmpeg warnings/diagnostics.
    bool verbose = false;
};

struct AudioStartResult {
    std::filesystem::path file_path;
    std::string filename;

    bool ok = false;
    std::string error_message;

    bool onset_detected = false;
    double onset_ms = 0.0;         // Exact audio start in milliseconds (from clip start 00:00.000)
    double onset_seconds = 0.0;    // Exact audio start in seconds

    // Media & signal metadata for diagnostics / threshold tuning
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

    // Signed timeline offset when Primary is placed at 00:00.000:
    //   timeline_offset_ms = T_primary_ms - T_secondary_ms
    //
    // Interpretation in a video editor:
    //   - Positive (+X ms): Secondary has LESS leading silence than Primary.
    //       -> Place Secondary starting at +X ms on the timeline (no head trim needed).
    //   - Negative (-X ms): Secondary has MORE leading silence than Primary.
    //       -> Trim X ms from the start (In-point = X ms) and place at 00:00.000,
    //          OR place the untrimmed clip at -X ms relative to Primary.
    double timeline_offset_ms = 0.0;
    double timeline_offset_seconds = 0.0;

    // Actionable editor values (assuming Primary sits at 00:00.000):
    double place_at_timeline_ms = 0.0;   // max(0, T_primary - T_secondary)
    double trim_clip_head_ms = 0.0;      // max(0, T_secondary - T_primary)

    // Optional frame equivalent using the clip's (or primary's) video FPS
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

} // namespace vaa
