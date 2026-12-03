#include "audio_onset_detector.hpp"
#include "time_format.hpp"

#include <algorithm>
#include <cmath>

namespace vaa {

namespace {

constexpr double kPi = 3.14159265358979323846;

} // namespace

AudioOnsetDetector::AudioOnsetDetector(int sample_rate, const DetectorConfig& config)
    : sample_rate_(std::max(1, sample_rate)),
      config_(config),
      threshold_linear_(db_to_linear(config.threshold_dbfs)) {

    rms_window_samples_ = std::max<std::size_t>(
        1, static_cast<std::size_t>(std::llround(config_.rms_window_ms * sample_rate_ / 1000.0)));
    hop_samples_ = std::max<std::size_t>(
        1, static_cast<std::size_t>(std::llround(config_.hop_ms * sample_rate_ / 1000.0)));
    confirm_samples_ = static_cast<std::size_t>(
        std::max<long long>(0, std::llround(config_.confirm_ms * sample_rate_ / 1000.0)));

    // 1-pole high-pass filter with ~10 Hz cutoff (phase distortion negligible for onset timing).
    const double cutoff_hz = 10.0;
    dc_r_ = std::exp(-2.0 * kPi * cutoff_hz / static_cast<double>(sample_rate_));

    sq_ring_.assign(rms_window_samples_, 0.0);

    // Keep enough lookback history to cover the entire confirmation period + 2x RMS window + margin.
    const std::size_t extra_margin = static_cast<std::size_t>(sample_rate_ / 20); // 50 ms
    const std::size_t lookback_size = confirm_samples_ + rms_window_samples_ * 2 + extra_margin;
    lookback_ring_.resize(std::max<std::size_t>(lookback_size, 2048));

    // Measure opening noise floor over first 250 ms (or until candidate starts).
    noise_floor_max_samples_ = static_cast<std::size_t>(std::max<long long>(1, sample_rate_ / 4));
    // Measure post-onset RMS over 250 ms after confirmation.
    post_onset_target_samples_ = static_cast<std::size_t>(std::max<long long>(1, sample_rate_ / 4));
}

void AudioOnsetDetector::recompute_window_sum_sq() {
    double sum = 0.0;
    for (std::size_t i = 0; i < sq_count_; ++i) {
        sum += sq_ring_[i];
    }
    sum_sq_ = sum;
}

void AudioOnsetDetector::push_samples(const float* samples, std::size_t count, double first_sample_time_sec) {
    if (!samples || count == 0) {
        return;
    }

    const double inv_sr = 1.0 / static_cast<double>(sample_rate_);

    for (std::size_t i = 0; i < count; ++i) {
        const double t_sec = first_sample_time_sec + static_cast<double>(i) * inv_sr;

        // Skip encoder priming / pre-roll samples that occur strictly before clip start 00:00.000.
        if (t_sec < 0.0) {
            continue;
        }

        double x = static_cast<double>(samples[i]);
        if (!std::isfinite(x)) {
            x = 0.0;
        }

        double y = x;
        if (config_.enable_dc_filter) {
            if (!dc_initialized_) {
                dc_prev_x_ = x;
                dc_prev_y_ = 0.0;
                dc_initialized_ = true;
                y = 0.0;
            } else {
                y = x - dc_prev_x_ + dc_r_ * dc_prev_y_;
                dc_prev_x_ = x;
                dc_prev_y_ = y;
            }
        }

        const double abs_y = std::abs(y);
        if (abs_y > overall_peak_) {
            overall_peak_ = abs_y;
        }

        // If onset is already confirmed, only accumulate post-onset level statistics.
        if (confirmed_) {
            if (!post_onset_done_) {
                post_onset_sum_sq_ += y * y;
                ++post_onset_samples_;
                if (post_onset_samples_ >= post_onset_target_samples_) {
                    post_onset_done_ = true;
                }
            }
            continue;
        }

        // Opening silence noise-floor diagnostic (before any candidate onset begins).
        if (!in_candidate_ && noise_floor_samples_ < noise_floor_max_samples_) {
            noise_floor_sum_sq_ += y * y;
            if (abs_y > noise_floor_peak_) {
                noise_floor_peak_ = abs_y;
            }
            ++noise_floor_samples_;
        }

        // Update sliding RMS ring buffer.
        const double sq = y * y;
        if (sq_count_ < rms_window_samples_) {
            sq_ring_[sq_head_] = sq;
            sum_sq_ += sq;
            ++sq_count_;
        } else {
            sum_sq_ -= sq_ring_[sq_head_];
            sq_ring_[sq_head_] = sq;
            sum_sq_ += sq;
            if (sum_sq_ < 0.0) {
                sum_sq_ = 0.0;
            }
        }
        sq_head_ = (sq_head_ + 1) % rms_window_samples_;

        // Periodically recompute sum_sq_ to avoid floating-point cancellation drift on long files.
        ++samples_since_resum_;
        if (samples_since_resum_ >= static_cast<std::uint64_t>(sample_rate_) * 10ULL) {
            recompute_window_sum_sq();
            samples_since_resum_ = 0;
        }

        // Store sample in lookback ring for sample-level attack backtracking.
        lookback_ring_[lookback_head_] = SamplePoint{static_cast<float>(y), t_sec};
        lookback_head_ = (lookback_head_ + 1) % lookback_ring_.size();
        if (lookback_count_ < lookback_ring_.size()) {
            ++lookback_count_;
        }

        last_sample_time_sec_ = t_sec;
        ++total_samples_;
        ++hop_accum_;

        if (hop_accum_ >= hop_samples_) {
            hop_accum_ = 0;
            evaluate_rms_hop();
        }
    }
}

void AudioOnsetDetector::evaluate_rms_hop() {
    if (confirmed_ || sq_count_ == 0) {
        return;
    }

    const double rms = std::sqrt(std::max(0.0, sum_sq_ / static_cast<double>(sq_count_)));
    const std::uint64_t current_idx = total_samples_ - 1; // 0-based index of newest sample

    if (rms >= threshold_linear_) {
        if (!in_candidate_) {
            in_candidate_ = true;
            candidate_trigger_sample_idx_ = current_idx;
            candidate_trigger_time_sec_ = last_sample_time_sec_;
            candidate_window_start_idx_ =
                (current_idx + 1 >= sq_count_) ? (current_idx + 1 - sq_count_) : 0;
        }

        const std::uint64_t sustained_samples = current_idx - candidate_trigger_sample_idx_;
        if (sustained_samples >= confirm_samples_) {
            confirmed_ = true;
            onset_sec_ = config_.backtrack_to_sample ? refine_onset_timestamp()
                                                     : candidate_trigger_time_sec_;
            if (onset_sec_ < 0.0) {
                onset_sec_ = 0.0;
            }
        }
    } else {
        // Dropped below threshold before confirmation completed -> transient noise/click.
        in_candidate_ = false;
    }
}

double AudioOnsetDetector::refine_onset_timestamp() const {
    if (lookback_count_ == 0 || total_samples_ == 0) {
        return candidate_trigger_time_sec_;
    }

    const std::uint64_t newest_idx = total_samples_ - 1;
    const std::uint64_t oldest_idx = total_samples_ - static_cast<std::uint64_t>(lookback_count_);

    auto get_sample = [&](std::uint64_t global_idx) -> const SamplePoint& {
        // Distance back from newest_idx (0 means newest sample).
        const std::size_t back = static_cast<std::size_t>(newest_idx - global_idx);
        const std::size_t newest_pos =
            (lookback_head_ + lookback_ring_.size() - 1) % lookback_ring_.size();
        const std::size_t pos =
            (newest_pos + lookback_ring_.size() - back) % lookback_ring_.size();
        return lookback_ring_[pos];
    };

    const std::uint64_t search_end = std::min(candidate_trigger_sample_idx_, newest_idx);
    const std::uint64_t search_start = std::max(candidate_window_start_idx_, oldest_idx);

    if (search_end < search_start) {
        return candidate_trigger_time_sec_;
    }

    // Bridge short waveform zero-crossings (up to ~2.5 ms, enough for a 100 Hz half-cycle)
    // while stopping before any preceding quiet gap so isolated clicks earlier in the RMS
    // window cannot pull the onset timestamp backwards.
    const std::size_t max_gap_samples = std::max<std::size_t>(
        1, static_cast<std::size_t>(std::llround(2.5 * sample_rate_ / 1000.0)));

    // First locate the latest sample in [search_start, search_end] whose |y| >= threshold.
    // Because RMS >= threshold at search_end, mathematically at least one sample satisfies this.
    std::uint64_t anchor = search_end;
    bool found_anchor = false;
    for (std::uint64_t idx = search_end + 1; idx-- > search_start;) {
        if (std::abs(get_sample(idx).value) >= threshold_linear_) {
            anchor = idx;
            found_anchor = true;
            break;
        }
    }

    if (!found_anchor) {
        return get_sample(search_start).time_sec;
    }

    // Walk backward from anchor until we encounter a quiet gap longer than max_gap_samples.
    std::uint64_t earliest_active = anchor;
    std::size_t quiet_run = 0;

    for (std::uint64_t idx = anchor; idx-- > search_start;) {
        if (std::abs(get_sample(idx).value) >= threshold_linear_) {
            earliest_active = idx;
            quiet_run = 0;
        } else {
            ++quiet_run;
            if (quiet_run > max_gap_samples) {
                break;
            }
        }
    }

    return get_sample(earliest_active).time_sec;
}

void AudioOnsetDetector::finalize() {
    if (!confirmed_ && hop_accum_ > 0) {
        hop_accum_ = 0;
        evaluate_rms_hop();
    }
    if (confirmed_ && !post_onset_done_) {
        post_onset_done_ = true;
    }
}

double AudioOnsetDetector::noise_floor_rms_dbfs() const {
    if (noise_floor_samples_ == 0) {
        return -120.0;
    }
    const double rms = std::sqrt(noise_floor_sum_sq_ / static_cast<double>(noise_floor_samples_));
    return linear_to_db(rms);
}

double AudioOnsetDetector::noise_floor_peak_dbfs() const {
    return linear_to_db(noise_floor_peak_);
}

double AudioOnsetDetector::post_onset_rms_dbfs() const {
    if (post_onset_samples_ == 0) {
        return -120.0;
    }
    const double rms = std::sqrt(post_onset_sum_sq_ / static_cast<double>(post_onset_samples_));
    return linear_to_db(rms);
}

double AudioOnsetDetector::overall_peak_dbfs() const {
    return linear_to_db(overall_peak_);
}

} // namespace vaa
