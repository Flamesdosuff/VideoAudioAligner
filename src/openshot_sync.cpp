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
 * Implementacion del sincronizador OpenShot (.osp) para el modo Alinear:
 * valida los videos de inputsvideos/ y actualiza o inserta sus clips con respaldo previo.
 */

#include "openshot_sync.hpp"
#include "openshot_common.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace fs = std::filesystem;

namespace vaa {

namespace {

struct TargetVideoInfo {
    std::string key;
    std::string role;
    std::string filename;
    std::string lower_filename;
    std::string canonical_lower;
    double timeline_offset_ms = 0.0;
    bool onset_ok = false;
};

std::vector<TargetVideoInfo> build_target_videos(const SyncReport& report) {
    std::vector<TargetVideoInfo> targets;

    auto make_target = [](const AudioStartResult& audio,
                          const std::string& role,
                          double offset_ms) -> TargetVideoInfo {
        TargetVideoInfo info;
        info.role = role;
        info.filename = audio.filename;
        info.lower_filename = openshot::to_lower_ascii(audio.filename);
        info.key = role + "/" + info.lower_filename;
        info.canonical_lower = openshot::canonical_lower_path(audio.file_path);
        info.timeline_offset_ms = offset_ms;
        info.onset_ok = audio.ok && audio.onset_detected;
        return info;
    };

    if (!report.primary.filename.empty()) {
        targets.push_back(make_target(report.primary, "primary", 0.0));
    }
    for (const auto& sec : report.secondaries) {
        if (!sec.audio.filename.empty()) {
            targets.push_back(make_target(sec.audio, "secondary", sec.timeline_offset_ms));
        }
    }
    return targets;
}

const TargetVideoInfo* match_inputsvideos_path(const fs::path& osp_dir,
                                               const std::string& osp_raw_path,
                                               const std::vector<TargetVideoInfo>& targets) {
    if (osp_raw_path.empty()) {
        return nullptr;
    }

    const std::string norm_lower =
        openshot::to_lower_ascii(openshot::normalize_slashes(osp_raw_path));
    fs::path raw_fs = openshot::utf8_to_path(osp_raw_path);
    fs::path resolved = raw_fs.is_absolute() ? raw_fs : (osp_dir / raw_fs);
    const std::string resolved_lower = openshot::canonical_lower_path(resolved);

    const bool mentions_inputsvideos =
        (norm_lower.find("inputsvideos/") != std::string::npos) ||
        (resolved_lower.find("inputsvideos/") != std::string::npos);

    if (!mentions_inputsvideos) {
        return nullptr;
    }

    for (const auto& t : targets) {
        if (!t.canonical_lower.empty() && resolved_lower == t.canonical_lower) {
            return &t;
        }
    }

    for (const auto& t : targets) {
        const std::string expected_suffix = "inputsvideos/" + t.role + "/" + t.lower_filename;
        if (norm_lower.size() >= expected_suffix.size() &&
            norm_lower.compare(norm_lower.size() - expected_suffix.size(),
                               expected_suffix.size(),
                               expected_suffix) == 0) {
            return &t;
        }
    }

    return nullptr;
}

}

bool OpenShotSync::load_and_validate(const fs::path& osp_path,
                                     const SyncReport& report,
                                     OpenShotValidationResult& out) {
    out = OpenShotValidationResult{};
    out.osp_path = osp_path;
    loaded_ = false;
    validated_ = false;

    if (!openshot::load_osp_root(osp_path, root_, out.fps_num, out.fps_den, out.project_fps,
                                 out.error_message)) {
        return false;
    }
    out.file_loaded = true;
    project_fps_ = out.project_fps;

    const JsonValue* files_val = root_.find("files");
    const JsonValue* clips_val = root_.find("clips");

    out.total_files_in_osp = static_cast<int>(files_val->as_array().size());
    out.total_clips_in_osp = static_cast<int>(clips_val->as_array().size());

    const auto targets = build_target_videos(report);
    out.expected_secondary_count = static_cast<int>(report.secondaries.size());

    const fs::path osp_dir = osp_path.parent_path();

    std::map<std::string, const JsonValue*> files_by_id;
    std::map<std::string, OpenShotMatchedAsset> matched_by_key;
    std::set<std::string> seen_protected;

    for (const auto& f : files_val->as_array()) {
        if (!f.is_object()) continue;
        const std::string fid = f.find("id") ? f.find("id")->as_string() : "";
        if (!fid.empty()) {
            files_by_id[fid] = &f;
        }
        const std::string raw_path = f.find("path") ? f.find("path")->as_string() : "";
        const std::string media_type =
            f.find("media_type") ? f.find("media_type")->as_string() : "unknown";

        const TargetVideoInfo* match = match_inputsvideos_path(osp_dir, raw_path, targets);
        if (match) {
            const bool meta_ok = openshot::has_valid_media_metadata(f);
            auto& entry = matched_by_key[match->key];
            entry.role = match->role;
            entry.filename = match->filename;
            entry.osp_path_str = raw_path;
            entry.file_id = fid;
            entry.has_valid_metadata = entry.has_valid_metadata || meta_ok;
            if (!meta_ok) {
                out.warnings.push_back(
                    "Archivo en 'files' con ruta de inputsvideos pero sin pixel_format/pixel_ratio: " +
                    match->filename);
            }
        } else if (!raw_path.empty()) {
            const std::string dedup = "files:" + raw_path;
            if (seen_protected.insert(dedup).second) {
                out.protected_assets.push_back(
                    OpenShotProtectedAsset{raw_path, media_type, "files"});
            }
        }
    }

    for (const auto& c : clips_val->as_array()) {
        if (!c.is_object()) continue;
        const JsonValue* reader = c.find("reader");
        std::string raw_path;
        bool meta_ok = false;

        if (reader && reader->is_object()) {
            if (const JsonValue* p = reader->find("path"); p && p->is_string()) {
                raw_path = p->as_string();
            }
            meta_ok = openshot::has_valid_media_metadata(*reader);
        }
        const std::string fid = c.find("file_id") ? c.find("file_id")->as_string() : "";
        if (raw_path.empty() && !fid.empty()) {
            auto it = files_by_id.find(fid);
            if (it != files_by_id.end() && it->second->find("path")) {
                raw_path = it->second->find("path")->as_string();
                meta_ok = openshot::has_valid_media_metadata(*it->second);
            }
        }

        const TargetVideoInfo* match = match_inputsvideos_path(osp_dir, raw_path, targets);
        if (match) {
            auto& entry = matched_by_key[match->key];
            entry.role = match->role;
            entry.filename = match->filename;
            if (entry.osp_path_str.empty()) entry.osp_path_str = raw_path;
            if (entry.file_id.empty()) entry.file_id = fid;
            entry.existing_clip_count += 1;
            entry.has_valid_metadata = entry.has_valid_metadata || meta_ok;
        } else if (!raw_path.empty()) {
            const std::string media_type =
                (reader && reader->find("media_type")) ? reader->find("media_type")->as_string()
                                                       : "asset";
            const std::string dedup = "clips:" + raw_path;
            if (seen_protected.insert(dedup).second) {
                out.protected_assets.push_back(
                    OpenShotProtectedAsset{raw_path, media_type, "clips"});
            }
        }
    }

    int valid_matched_count = 0;
    for (const auto& t : targets) {
        auto it = matched_by_key.find(t.key);
        if (it != matched_by_key.end()) {
            out.matched_assets.push_back(it->second);
            if (it->second.has_valid_metadata) {
                ++valid_matched_count;
                if (t.role == "primary") {
                    out.primary_found = true;
                } else {
                    ++out.matched_secondary_count;
                }
            }
        } else {
            out.missing_from_osp.push_back(t.role + "/" + t.filename);
        }
    }

    if (valid_matched_count == 0) {
        out.is_valid = false;
        out.error_message =
            "El proyecto .osp NO contiene videos validos de 'inputsvideos/' (con path, "
            "pixel_format y pixel_ratio) que coincidan con los videos analizados. No se modificara.";
        return false;
    }

    if (!out.primary_found) {
        out.warnings.push_back(
            "El video primary no se encontro en este .osp; solo se sincronizaran los videos "
            "secundarios encontrados usando 00:00.000 como referencia del primary.");
    }
    if (out.matched_secondary_count == 0 && !report.secondaries.empty()) {
        out.warnings.push_back(
            "No se encontro ningun video de inputsvideos/secondary/ en este .osp.");
    }

    osp_path_ = osp_path;
    loaded_ = true;
    validated_ = true;
    out.is_valid = true;
    return true;
}

OpenShotSyncSummary OpenShotSync::apply_and_save(const SyncReport& report,
                                                 const OpenShotSyncOptions& options) {
    OpenShotSyncSummary summary;
    summary.osp_path = osp_path_;

    if (!loaded_ || !validated_) {
        summary.error_message = "El proyecto .osp no ha sido cargado y validado.";
        return summary;
    }

    JsonValue* files_val = root_.find("files");
    JsonValue* clips_val = root_.find("clips");
    if (!files_val || !files_val->is_array() || !clips_val || !clips_val->is_array()) {
        summary.error_message = "Estructura interna del .osp invalida.";
        return summary;
    }

    const auto targets = build_target_videos(report);
    const fs::path osp_dir = osp_path_.parent_path();

    std::set<std::string> used_ids;
    std::map<std::string, const JsonValue*> files_by_id;
    std::map<std::string, const JsonValue*> matched_file_by_key;

    for (const auto& f : files_val->as_array()) {
        if (!f.is_object()) continue;
        const std::string fid = f.find("id") ? f.find("id")->as_string() : "";
        if (!fid.empty()) {
            used_ids.insert(fid);
            files_by_id[fid] = &f;
        }
        const std::string raw_path = f.find("path") ? f.find("path")->as_string() : "";
        const TargetVideoInfo* match = match_inputsvideos_path(osp_dir, raw_path, targets);
        if (match && openshot::has_valid_media_metadata(f)) {
            matched_file_by_key[match->key] = &f;
        }
    }

    JsonValue* layers_val = root_.find("layers");
    std::set<std::int64_t> existing_layers;
    std::int64_t max_layer_num = 0;
    if (layers_val && layers_val->is_array()) {
        for (const auto& l : layers_val->as_array()) {
            if (!l.is_object()) continue;
            if (const JsonValue* idv = l.find("id"); idv && idv->is_string()) {
                used_ids.insert(idv->as_string());
            }
            if (const JsonValue* nv = l.find("number"); nv && nv->is_number()) {
                const std::int64_t num = nv->as_int64(0);
                existing_layers.insert(num);
                max_layer_num = std::max(max_layer_num, num);
            }
        }
    }

    std::set<std::int64_t> occupied_layers;
    std::set<std::string> keys_already_on_timeline;
    double max_clip_end_timeline = 0.0;

    for (auto& clip : clips_val->as_array()) {
        if (!clip.is_object()) continue;

        if (const JsonValue* cid = clip.find("id"); cid && cid->is_string()) {
            used_ids.insert(cid->as_string());
        }
        if (const JsonValue* lv = clip.find("layer"); lv && lv->is_number()) {
            occupied_layers.insert(lv->as_int64(0));
        }

        const JsonValue* reader = clip.find("reader");
        std::string raw_path;
        bool meta_ok = false;
        if (reader && reader->is_object()) {
            if (const JsonValue* pv = reader->find("path"); pv && pv->is_string()) {
                raw_path = pv->as_string();
            }
            meta_ok = openshot::has_valid_media_metadata(*reader);
        }
        const std::string fid = clip.find("file_id") ? clip.find("file_id")->as_string() : "";
        if (raw_path.empty() && !fid.empty()) {
            auto it = files_by_id.find(fid);
            if (it != files_by_id.end() && it->second->find("path")) {
                raw_path = it->second->find("path")->as_string();
                meta_ok = openshot::has_valid_media_metadata(*it->second);
            }
        }

        const TargetVideoInfo* match = match_inputsvideos_path(osp_dir, raw_path, targets);
        if (!match || !meta_ok || !match->onset_ok) {
            ++summary.protected_clips_untouched;
            continue;
        }

        keys_already_on_timeline.insert(match->key);

        const double old_pos = clip.find("position") ? clip.find("position")->as_double(0.0) : 0.0;
        const double old_start = clip.find("start") ? clip.find("start")->as_double(0.0) : 0.0;
        const double clip_end =
            clip.find("end")
                ? clip.find("end")->as_double(clip.find("duration") ? clip.find("duration")->as_double(0.0) : 0.0)
                : (clip.find("duration") ? clip.find("duration")->as_double(0.0) : 0.0);

        double new_pos = 0.0;
        double new_start = 0.0;
        if (match->role == "primary") {
            new_pos = 0.0;
            new_start = 0.0;
        } else if (match->timeline_offset_ms >= 0.0) {
            new_pos = openshot::quantize_time_sec(match->timeline_offset_ms / 1000.0,
                                                  project_fps_,
                                                  options.snap_to_fps);
            new_start = 0.0;
        } else {
            new_pos = 0.0;
            new_start = openshot::quantize_time_sec((-match->timeline_offset_ms) / 1000.0,
                                                    project_fps_,
                                                    options.snap_to_fps);
            if (clip_end > 0.001 && new_start >= clip_end) {
                new_start = std::max(0.0, clip_end - 0.001);
            }
        }

        clip.set("position", openshot::make_time_json(new_pos, options.snap_to_fps));
        clip.set("start", openshot::make_time_json(new_start, options.snap_to_fps));

        const double effective_end = new_pos + std::max(0.0, clip_end - new_start);
        max_clip_end_timeline = std::max(max_clip_end_timeline, effective_end);

        OpenShotClipChange ch;
        ch.action = "MOVED";
        ch.role = match->role;
        ch.filename = match->filename;
        ch.clip_id = clip.find("id") ? clip.find("id")->as_string() : "";
        ch.layer = clip.find("layer") ? clip.find("layer")->as_int64(0) : 0;
        ch.old_position_sec = old_pos;
        ch.new_position_sec = new_pos;
        ch.old_start_sec = old_start;
        ch.new_start_sec = new_start;
        ch.target_offset_ms = match->timeline_offset_ms;
        summary.changes.push_back(std::move(ch));
        ++summary.clips_moved;
    }

    if (options.insert_unplaced_files) {
        if (!layers_val || !layers_val->is_array()) {
            root_.set("layers", JsonValue::make_array());
            layers_val = root_.find("layers");
        }

        auto allocate_free_layer = [&]() -> std::int64_t {
            for (std::int64_t num : existing_layers) {
                if (occupied_layers.count(num) == 0) {
                    occupied_layers.insert(num);
                    return num;
                }
            }
            const std::int64_t next_num = (max_layer_num > 0 ? max_layer_num : 0) + openshot::kLayerStep;
            max_layer_num = next_num;
            existing_layers.insert(next_num);
            occupied_layers.insert(next_num);

            JsonValue layer = JsonValue::make_object();
            layer.set("id", JsonValue::make_string(openshot::generate_id(used_ids)));
            layer.set("label", JsonValue::make_string(""));
            layer.set("number", JsonValue::make_int(next_num));
            layer.set("y", JsonValue::make_int(0));
            layer.set("lock", JsonValue::make_bool(false));
            layers_val->as_array().push_back(std::move(layer));
            ++summary.layers_added;
            return next_num;
        };

        for (const auto& t : targets) {
            if (!t.onset_ok) continue;
            if (keys_already_on_timeline.count(t.key) > 0) continue;

            auto fit = matched_file_by_key.find(t.key);
            if (fit == matched_file_by_key.end()) continue;

            const JsonValue& file_obj = *fit->second;
            const double dur =
                file_obj.find("duration") ? file_obj.find("duration")->as_double(0.0) : 0.0;

            double new_pos = 0.0;
            double new_start = 0.0;
            if (t.role == "primary") {
                new_pos = 0.0;
                new_start = 0.0;
            } else if (t.timeline_offset_ms >= 0.0) {
                new_pos = openshot::quantize_time_sec(t.timeline_offset_ms / 1000.0,
                                                      project_fps_,
                                                      options.snap_to_fps);
                new_start = 0.0;
            } else {
                new_pos = 0.0;
                new_start = openshot::quantize_time_sec((-t.timeline_offset_ms) / 1000.0,
                                                        project_fps_,
                                                        options.snap_to_fps);
                if (dur > 0.001 && new_start >= dur) {
                    new_start = std::max(0.0, dur - 0.001);
                }
            }

            const std::int64_t layer_num = allocate_free_layer();
            JsonValue new_clip = openshot::build_clip_entry(
                file_obj, t.filename, layer_num, new_pos, new_start, options.snap_to_fps, used_ids);
            const std::string new_clip_id =
                new_clip.find("id") ? new_clip.find("id")->as_string() : "";

            clips_val->as_array().push_back(std::move(new_clip));

            const double effective_end = new_pos + std::max(0.0, dur - new_start);
            max_clip_end_timeline = std::max(max_clip_end_timeline, effective_end);

            OpenShotClipChange ch;
            ch.action = "ADDED";
            ch.role = t.role;
            ch.filename = t.filename;
            ch.clip_id = new_clip_id;
            ch.layer = layer_num;
            ch.old_position_sec = 0.0;
            ch.new_position_sec = new_pos;
            ch.old_start_sec = 0.0;
            ch.new_start_sec = new_start;
            ch.target_offset_ms = t.timeline_offset_ms;
            summary.changes.push_back(std::move(ch));
            ++summary.clips_added;
        }
    }

    if (JsonValue* proj_dur = root_.find("duration"); proj_dur && proj_dur->is_number()) {
        if (max_clip_end_timeline > proj_dur->as_double(0.0)) {
            root_.set("duration", JsonValue::make_int(static_cast<std::int64_t>(
                                      std::ceil(max_clip_end_timeline + 10.0))));
        }
    }

    if (!openshot::save_osp_root(osp_path_, root_, options.create_backup,
                                 summary.backup_path, summary.error_message)) {
        return summary;
    }

    summary.ok = true;
    return summary;
}

}
