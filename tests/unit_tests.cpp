#include "audio_onset_detector.hpp"
#include "sync_calculator.hpp"
#include "time_format.hpp"
#include "types.hpp"

#include <cmath>
#include <iostream>
#include <random>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846;

bool expect_near(const char* name, double actual, double expected, double tol) {
    if (std::abs(actual - expected) > tol) {
        std::cerr << "[FAIL] " << name << ": expected " << expected << " (+/- " << tol
                  << "), got " << actual << "\n";
        return false;
    }
    std::cout << "[PASS] " << name << " (actual=" << actual << ", expected=" << expected << ")\n";
    return true;
}

bool expect_true(const char* name, bool cond) {
    if (!cond) {
        std::cerr << "[FAIL] " << name << "\n";
        return false;
    }
    std::cout << "[PASS] " << name << "\n";
    return true;
}

// Generates mono PCM: silence + optional noise floor + optional clicks + sine tone starting at onset_sec
std::vector<float> make_test_signal(int sr,
                                    double total_sec,
                                    double onset_sec,
                                    double tone_amp,
                                    double noise_amp,
                                    const std::vector<std::pair<double, double>>& clicks_sec_dur,
                                    double dc_offset = 0.0) {
    const std::size_t n = static_cast<std::size_t>(std::llround(total_sec * sr));
    std::vector<float> buf(n, 0.0f);
    std::mt19937 rng(42);
    std::uniform_real_distribution<double> dist(-1.0, 1.0);

    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(sr);
        double sample = dc_offset + noise_amp * dist(rng);

        for (const auto& [click_t, click_dur] : clicks_sec_dur) {
            if (t >= click_t && t < click_t + click_dur) {
                sample += 0.5 * std::sin(2.0 * kPi * 2000.0 * (t - click_t));
            }
        }

        if (t >= onset_sec) {
            const double dt = t - onset_sec;
            sample += tone_amp * std::sin(2.0 * kPi * 440.0 * dt);
        }
        buf[i] = static_cast<float>(sample);
    }
    return buf;
}

} // namespace

int main() {
    bool all_ok = true;
    constexpr int kSr = 48000;

    // 1. Clean silence followed by music at exact 12.450 s
    {
        vaa::DetectorConfig cfg;
        cfg.threshold_dbfs = -35.0;
        cfg.confirm_ms = 40.0;
        vaa::AudioOnsetDetector det(kSr, cfg);
        auto sig = make_test_signal(kSr, 14.0, 12.450, 0.4, 0.0, {});
        det.push_samples(sig.data(), sig.size(), 0.0);
        det.finalize();
        all_ok &= expect_true("clean_onset_detected", det.is_confirmed());
        all_ok &= expect_near("clean_onset_12450ms", det.onset_ms(), 12450.0, 1.0);
    }

    // 2. Room noise (-55 dBFS) + two isolated 10 ms clicks + DC offset + music at 3.250 s
    {
        vaa::DetectorConfig cfg;
        cfg.threshold_dbfs = -35.0;
        cfg.confirm_ms = 40.0;
        vaa::AudioOnsetDetector det(kSr, cfg);
        auto sig = make_test_signal(
            kSr,
            5.0,
            3.250,
            0.35,
            vaa::db_to_linear(-55.0),
            {{0.800, 0.008}, {1.900, 0.015}},
            0.15 // strong DC offset must be rejected by DC filter
        );
        det.push_samples(sig.data(), sig.size(), 0.0);
        det.finalize();
        all_ok &= expect_true("noisy_clicks_onset_detected", det.is_confirmed());
        all_ok &= expect_near("noisy_clicks_onset_3250ms", det.onset_ms(), 3250.0, 1.5);
    }

    // 3. Pure silence -> must NOT detect onset
    {
        vaa::DetectorConfig cfg;
        cfg.threshold_dbfs = -35.0;
        cfg.confirm_ms = 40.0;
        vaa::AudioOnsetDetector det(kSr, cfg);
        auto sig = make_test_signal(kSr, 2.0, 99.0, 0.0, vaa::db_to_linear(-60.0), {});
        det.push_samples(sig.data(), sig.size(), 0.0);
        det.finalize();
        all_ok &= expect_true("silence_not_detected", !det.is_confirmed());
    }

    // 4. Sync math: Primary = 12.450 s, Secondary = 15.100 s -> offset = -2.650 s, trim head = 2.650 s
    {
        vaa::AudioStartResult primary;
        primary.ok = true;
        primary.onset_detected = true;
        primary.onset_ms = 12450.0;
        primary.onset_seconds = 12.450;
        primary.video_fps = 30.0;

        vaa::AudioStartResult secondary;
        secondary.ok = true;
        secondary.onset_detected = true;
        secondary.onset_ms = 15100.0;
        secondary.onset_seconds = 15.100;

        auto sync = vaa::compute_sync_entry(primary, secondary);
        all_ok &= expect_near("sync_neg_offset_ms", sync.timeline_offset_ms, -2650.0, 1e-6);
        all_ok &= expect_near("sync_neg_trim_head_ms", sync.trim_clip_head_ms, 2650.0, 1e-6);
        all_ok &= expect_near("sync_neg_place_at_ms", sync.place_at_timeline_ms, 0.0, 1e-6);
        all_ok &= expect_true("sync_neg_timecode",
                              vaa::format_timecode_ms(sync.timeline_offset_ms, true) == "-00:02.650");
    }

    // 5. Sync math: Primary = 15.100 s, Secondary = 12.450 s -> offset = +2.650 s, place at 00:02.650
    {
        vaa::AudioStartResult primary;
        primary.ok = true;
        primary.onset_detected = true;
        primary.onset_ms = 15100.0;
        primary.onset_seconds = 15.100;

        vaa::AudioStartResult secondary;
        secondary.ok = true;
        secondary.onset_detected = true;
        secondary.onset_ms = 12450.0;
        secondary.onset_seconds = 12.450;

        auto sync = vaa::compute_sync_entry(primary, secondary);
        all_ok &= expect_near("sync_pos_offset_ms", sync.timeline_offset_ms, 2650.0, 1e-6);
        all_ok &= expect_near("sync_pos_trim_head_ms", sync.trim_clip_head_ms, 0.0, 1e-6);
        all_ok &= expect_near("sync_pos_place_at_ms", sync.place_at_timeline_ms, 2650.0, 1e-6);
        all_ok &= expect_true("sync_pos_timecode",
                              vaa::format_timecode_ms(sync.timeline_offset_ms, true) == "+00:02.650");
    }

    return all_ok ? 0 : 1;
}
