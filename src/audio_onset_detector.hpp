#pragma once

#include "types.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vaa {

// Streaming audio onset detector designed for videos that start in silence
// (with optional room tone, mic hiss, or isolated clicks) before music starts.
//
// Algorithm:
//   1. Optional 1-pole high-pass DC-blocker (~10 Hz) to suppress DC offset / subsonic rumble.
//   2. Sliding short-time RMS window (default 10 ms) evaluated every hop (default 1 ms).
//   3. Sustained confirmation: RMS must remain >= threshold continuously for confirm_ms
//      (default 40 ms), rejecting transient pops/clicks/static spikes.
//   4. Sample-accurate attack backtracking: once confirmed, walks backward inside the
//      leading attack window to locate the exact first sample crossing the threshold
//      (bridging sub-2ms zero-crossings while stopping at silent gaps).
class AudioOnsetDetector {
public:
    AudioOnsetDetector(int sample_rate, const DetectorConfig& config);

    // Feeds a block of mono normalized float32 PCM samples [-1.0, +1.0].
    // first_sample_time_sec is the timestamp of samples[0] relative to clip start (0.0 s).
    void push_samples(const float* samples, std::size_t count, double first_sample_time_sec);

    // Call once all samples have been pushed (handles edge cases near EOF).
    void finalize();

    bool is_confirmed() const { return confirmed_; }
    bool ready_for_early_stop() const { return confirmed_ && post_onset_done_; }

    double onset_seconds() const { return onset_sec_; }
    double onset_ms() const { return onset_sec_ * 1000.0; }

    double noise_floor_rms_dbfs() const;
    double noise_floor_peak_dbfs() const;
    double post_onset_rms_dbfs() const;
    double overall_peak_dbfs() const;

private:
    struct SamplePoint {
        float value = 0.0f;
        double time_sec = 0.0;
    };

    void evaluate_rms_hop();
    double refine_onset_timestamp() const;
    void recompute_window_sum_sq();

    int sample_rate_ = 48000;
    DetectorConfig config_;
    double threshold_linear_ = 0.01778279;

    // Window & hop sizes in samples
    std::size_t rms_window_samples_ = 480;
    std::size_t hop_samples_ = 48;
    std::size_t confirm_samples_ = 1920;
    std::size_t post_onset_target_samples_ = 12000;

    // DC-blocker filter state: y[n] = x[n] - x[n-1] + R * y[n-1]
    bool dc_initialized_ = false;
    double dc_r_ = 0.9985;
    double dc_prev_x_ = 0.0;
    double dc_prev_y_ = 0.0;

    // Sliding RMS ring buffer
    std::vector<double> sq_ring_;
    std::size_t sq_head_ = 0;
    std::size_t sq_count_ = 0;
    double sum_sq_ = 0.0;
    std::uint64_t samples_since_resum_ = 0;

    // Lookback ring buffer for sample-accurate backtracking
    std::vector<SamplePoint> lookback_ring_;
    std::size_t lookback_head_ = 0;
    std::size_t lookback_count_ = 0;

    // Global processed sample counter (for samples at t >= 0.0)
    std::uint64_t total_samples_ = 0;
    std::size_t hop_accum_ = 0;
    double last_sample_time_sec_ = 0.0;

    // Candidate & confirmation state
    bool in_candidate_ = false;
    std::uint64_t candidate_trigger_sample_idx_ = 0;
    double candidate_trigger_time_sec_ = 0.0;
    std::uint64_t candidate_window_start_idx_ = 0;

    bool confirmed_ = false;
    double onset_sec_ = 0.0;

    // Diagnostics: opening noise floor, post-onset level, overall peak
    std::uint64_t noise_floor_max_samples_ = 12000; // first ~250 ms before onset
    std::uint64_t noise_floor_samples_ = 0;
    double noise_floor_sum_sq_ = 0.0;
    double noise_floor_peak_ = 0.0;

    bool post_onset_done_ = false;
    std::uint64_t post_onset_samples_ = 0;
    double post_onset_sum_sq_ = 0.0;

    double overall_peak_ = 0.0;
};

} // namespace vaa
