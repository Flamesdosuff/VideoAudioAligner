/*
 * AVAOC (Aligner Video Audio and Other Cases) - Exact audio start detector and timeline synchronizer for musical videos and OpenShot (.osp).
 * Copyright (C) 2026  Diego Teren Lara Montero (Flamesdostuff)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published
 * by the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * Pruebas unitarias (CTest) que validan el detector de inicio de audio,
 * el calculo de offsets, el parser JSON y la sincronizacion de proyectos OpenShot (.osp).
 */

#include "audio_onset_detector.hpp"
#include "json_value.hpp"
#include "openshot_project.hpp"
#include "sync_calculator.hpp"
#include "time_format.hpp"
#include "types.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <vector>

namespace fs = std::filesystem;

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

bool write_text_file(const fs::path& p, const std::string& content) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    return out.good();
}

std::string read_text_file(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

}

int main() {
    bool all_ok = true;
    constexpr int kSr = 48000;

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
            0.15
        );
        det.push_samples(sig.data(), sig.size(), 0.0);
        det.finalize();
        all_ok &= expect_true("noisy_clicks_onset_detected", det.is_confirmed());
        all_ok &= expect_near("noisy_clicks_onset_3250ms", det.onset_ms(), 3250.0, 1.5);
    }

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

    {
        const std::string sample = R"({"z": 56.40306091308594, "a": [true, false, null, "hola \"mundo\""]})";
        vaa::JsonValue root;
        std::string err;
        all_ok &= expect_true("json_parse_ok", vaa::JsonValue::parse(sample, root, err));
        all_ok &= expect_true("json_preserves_order",
                              root.as_object().size() == 2 && root.as_object()[0].first == "z");
        all_ok &= expect_true("json_preserves_raw_number",
                              root.find("z")->raw_number() == "56.40306091308594");
    }

    {
        const fs::path tmp_dir = fs::temp_directory_path() / "vaa_osp_unit_test";
        std::error_code ec;
        fs::remove_all(tmp_dir, ec);
        fs::create_directories(tmp_dir, ec);

        vaa::SyncReport report;
        report.primary.ok = true;
        report.primary.onset_detected = true;
        report.primary.filename = "main.mp4";
        report.primary.file_path = tmp_dir / "inputsvideos" / "primary" / "main.mp4";
        report.primary.onset_ms = 2000.0;
        report.primary.onset_seconds = 2.0;

        vaa::AudioStartResult sec1;
        sec1.ok = true;
        sec1.onset_detected = true;
        sec1.filename = "cam1.mp4";
        sec1.file_path = tmp_dir / "inputsvideos" / "secondary" / "cam1.mp4";
        sec1.onset_ms = 435.6;
        sec1.onset_seconds = 0.4356;

        vaa::AudioStartResult sec2;
        sec2.ok = true;
        sec2.onset_detected = true;
        sec2.filename = "cam2.mp4";
        sec2.file_path = tmp_dir / "inputsvideos" / "secondary" / "cam2.mp4";
        sec2.onset_ms = 4650.2;
        sec2.onset_seconds = 4.6502;

        report.secondaries.push_back(vaa::compute_sync_entry(report.primary, sec1));
        report.secondaries.push_back(vaa::compute_sync_entry(report.primary, sec2));

        const fs::path invalid_osp = tmp_dir / "invalid.osp";
        write_text_file(invalid_osp, R"({
            "fps": { "num": 60, "den": 1 },
            "files": [
                { "id": "F1", "media_type": "image", "path": "Downloads/logo.png", "pixel_format": 0, "pixel_ratio": { "num": 1, "den": 1 } }
            ],
            "clips": [],
            "layers": []
        })");
        {
            vaa::OpenShotProject proj;
            vaa::OpenShotValidationResult val;
            all_ok &= expect_true("osp_rejects_non_inputsvideos",
                                  !proj.load_and_validate(invalid_osp, report, val) && !val.is_valid);
        }

        const fs::path valid_osp = tmp_dir / "valid.osp";
        write_text_file(valid_osp, R"({
            "fps": { "num": 60, "den": 1 },
            "duration": 300,
            "files": [
                { "id": "F_PRI", "media_type": "video", "duration": 40.0, "path": "inputsvideos/primary/main.mp4", "pixel_format": 0, "pixel_ratio": { "num": 1, "den": 1 } },
                { "id": "F_S1",  "media_type": "video", "duration": 38.0, "path": "inputsvideos/secondary/cam1.mp4", "pixel_format": 0, "pixel_ratio": { "num": 1, "den": 1 } },
                { "id": "F_S2",  "media_type": "video", "duration": 42.0, "path": "inputsvideos/secondary/cam2.mp4", "pixel_format": 0, "pixel_ratio": { "num": 1, "den": 1 } },
                { "id": "F_PNG", "media_type": "image", "duration": 10.0, "path": "Downloads/overlay.png", "pixel_format": 0, "pixel_ratio": { "num": 1, "den": 1 } }
            ],
            "layers": [
                { "id": "L1", "label": "", "number": 1000000, "y": 0, "lock": false },
                { "id": "L2", "label": "", "number": 2000000, "y": 0, "lock": false }
            ],
            "clips": [
                {
                    "id": "C_S1", "file_id": "F_S1", "layer": 2000000, "position": 0, "start": 0, "end": 38.0, "duration": 38.0,
                    "reader": { "path": "inputsvideos/secondary/cam1.mp4", "pixel_format": 0, "pixel_ratio": { "num": 1, "den": 1 } }
                },
                {
                    "id": "C_PNG", "file_id": "F_PNG", "layer": 1000000, "position": 5.25, "start": 0, "end": 10.0, "duration": 10.0,
                    "reader": { "media_type": "image", "path": "Downloads/overlay.png", "pixel_format": 0, "pixel_ratio": { "num": 1, "den": 1 } }
                }
            ]
        })");

        {
            vaa::OpenShotProject proj;
            vaa::OpenShotValidationResult val;
            all_ok &= expect_true("osp_validates_mixed_project",
                                  proj.load_and_validate(valid_osp, report, val) && val.is_valid);
            all_ok &= expect_true("osp_detects_protected_png", !val.protected_assets.empty());

            vaa::OpenShotSyncOptions sync_opts;
            sync_opts.snap_to_fps = false;
            sync_opts.insert_unplaced_files = true;
            sync_opts.create_backup = true;

            const auto summary = proj.apply_sync_and_save(report, sync_opts);
            all_ok &= expect_true("osp_save_ok", summary.ok);
            all_ok &= expect_true("osp_backup_created", fs::exists(summary.backup_path));
            all_ok &= expect_true("osp_counts_ok",
                                  summary.clips_moved == 1 && summary.clips_added == 2 &&
                                  summary.protected_clips_untouched == 1 && summary.layers_added == 2);

            vaa::JsonValue saved;
            std::string err;
            all_ok &= expect_true("osp_saved_json_valid",
                                  vaa::JsonValue::parse(read_text_file(valid_osp), saved, err));
            const auto& clips = saved.find("clips")->as_array();
            all_ok &= expect_true("osp_saved_clip_count_4", clips.size() == 4);

            for (const auto& c : clips) {
                const std::string fid = c.find("file_id")->as_string();
                if (fid == "F_S1") {
                    all_ok &= expect_near("osp_cam1_pos", c.find("position")->as_double(), 1.564, 1e-6);
                    all_ok &= expect_near("osp_cam1_start", c.find("start")->as_double(), 0.0, 1e-6);
                } else if (fid == "F_PNG") {
                    all_ok &= expect_near("osp_png_untouched_pos", c.find("position")->as_double(), 5.25, 1e-6);
                } else if (fid == "F_PRI") {
                    all_ok &= expect_near("osp_primary_pos", c.find("position")->as_double(), 0.0, 1e-6);
                } else if (fid == "F_S2") {
                    all_ok &= expect_near("osp_cam2_neg_pos", c.find("position")->as_double(), 0.0, 1e-6);
                    all_ok &= expect_near("osp_cam2_neg_start", c.find("start")->as_double(), 2.65, 1e-6);
                }
            }
        }

        fs::remove_all(tmp_dir, ec);
    }

    return all_ok ? 0 : 1;
}
