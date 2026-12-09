/*
 * Declaracion del detector streaming de inicio de audio basado en filtro DC,
 * ventana RMS deslizante, ventana de confirmacion continua y refinamiento al sample.
 */

#pragma once

#include "types.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vaa {

class AudioOnsetDetector {
public:
    AudioOnsetDetector(int sample_rate, const DetectorConfig& config);

    void push_samples(const float* samples, std::size_t count, double first_sample_time_sec);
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

    std::size_t rms_window_samples_ = 480;
    std::size_t hop_samples_ = 48;
    std::size_t confirm_samples_ = 1920;
    std::size_t post_onset_target_samples_ = 12000;

    bool dc_initialized_ = false;
    double dc_r_ = 0.9985;
    double dc_prev_x_ = 0.0;
    double dc_prev_y_ = 0.0;

    std::vector<double> sq_ring_;
    std::size_t sq_head_ = 0;
    std::size_t sq_count_ = 0;
    double sum_sq_ = 0.0;
    std::uint64_t samples_since_resum_ = 0;

    std::vector<SamplePoint> lookback_ring_;
    std::size_t lookback_head_ = 0;
    std::size_t lookback_count_ = 0;

    std::uint64_t total_samples_ = 0;
    std::size_t hop_accum_ = 0;
    double last_sample_time_sec_ = 0.0;

    bool in_candidate_ = false;
    std::uint64_t candidate_trigger_sample_idx_ = 0;
    double candidate_trigger_time_sec_ = 0.0;
    std::uint64_t candidate_window_start_idx_ = 0;

    bool confirmed_ = false;
    double onset_sec_ = 0.0;

    std::uint64_t noise_floor_max_samples_ = 12000;
    std::uint64_t noise_floor_samples_ = 0;
    double noise_floor_sum_sq_ = 0.0;
    double noise_floor_peak_ = 0.0;

    bool post_onset_done_ = false;
    std::uint64_t post_onset_samples_ = 0;
    double post_onset_sum_sq_ = 0.0;

    double overall_peak_ = 0.0;
};

}
