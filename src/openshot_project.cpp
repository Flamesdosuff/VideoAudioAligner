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
 * Implementacion de la integracion con OpenShot (.osp): lista proyectos, valida rutas
 * y metadatos de inputsvideos, protege assets externos y actualiza posiciones con respaldo.
 */

#include "openshot_project.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <numeric>
#include <random>
#include <set>
#include <sstream>

namespace fs = std::filesystem;

namespace vaa {

namespace {

std::string to_lower_ascii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return s;
}

std::string path_to_utf8(const fs::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

fs::path utf8_to_path(std::string_view utf8) {
    return fs::path(std::u8string(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

std::string normalize_slashes(std::string s) {
    for (char& c : s) {
        if (c == '\\') c = '/';
    }
    return s;
}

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
        info.lower_filename = to_lower_ascii(audio.filename);
        info.key = role + "/" + info.lower_filename;
        std::error_code ec;
        const fs::path canon = fs::weakly_canonical(audio.file_path, ec);
        info.canonical_lower =
            to_lower_ascii(normalize_slashes(path_to_utf8(ec ? audio.file_path : canon)));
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

    const std::string norm = normalize_slashes(osp_raw_path);
    const std::string norm_lower = to_lower_ascii(norm);

    fs::path raw_fs = utf8_to_path(osp_raw_path);
    fs::path resolved = raw_fs.is_absolute() ? raw_fs : (osp_dir / raw_fs);
    std::error_code ec;
    const fs::path canon = fs::weakly_canonical(resolved, ec);
    const std::string resolved_lower =
        to_lower_ascii(normalize_slashes(path_to_utf8(ec ? resolved : canon)));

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

bool has_valid_openshot_media_metadata(const JsonValue& media_obj) {
    if (!media_obj.is_object()) {
        return false;
    }
    const JsonValue* path_v = media_obj.find("path");
    const JsonValue* pf_v = media_obj.find("pixel_format");
    const JsonValue* pr_v = media_obj.find("pixel_ratio");
    if (!path_v || !path_v->is_string() || path_v->as_string().empty()) {
        return false;
    }
    if (!pf_v || !pf_v->is_number()) {
        return false;
    }
    if (!pr_v || !pr_v->is_object()) {
        return false;
    }
    const JsonValue* num_v = pr_v->find("num");
    const JsonValue* den_v = pr_v->find("den");
    if (!num_v || !num_v->is_number() || !den_v || !den_v->is_number()) {
        return false;
    }
    return true;
}

double quantize_time_sec(double seconds, double project_fps, bool snap_to_fps) {
    if (!std::isfinite(seconds) || seconds <= 0.0) {
        return 0.0;
    }
    if (snap_to_fps && project_fps > 0.0) {
        const double frames = std::round(seconds * project_fps);
        return frames / project_fps;
    }
    return std::round(seconds * 1000.0) / 1000.0;
}

JsonValue make_time_json(double seconds, bool snap_to_fps) {
    if (std::abs(seconds) < 1e-9) {
        return JsonValue::make_int(0);
    }
    return JsonValue::make_number(seconds, snap_to_fps ? 12 : 3);
}

std::string generate_openshot_id(std::set<std::string>& used_ids) {
    static constexpr char kChars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    static thread_local std::mt19937 rng{std::random_device{}()};
    std::uniform_int_distribution<std::size_t> dist(0, sizeof(kChars) - 2);

    for (int attempt = 0; attempt < 1000; ++attempt) {
        std::string id(10, 'A');
        for (char& c : id) {
            c = kChars[dist(rng)];
        }
        if (used_ids.insert(id).second) {
            return id;
        }
    }
    std::string fallback = "VAA" + std::to_string(used_ids.size());
    used_ids.insert(fallback);
    return fallback;
}

JsonValue make_openshot_keyframe(double y_val) {
    JsonValue co = JsonValue::make_object();
    co.set("X", JsonValue::make_raw_number("1.0", 1.0));
    co.set("Y", JsonValue::make_number(y_val, 6));

    JsonValue hl = JsonValue::make_object();
    hl.set("X", JsonValue::make_raw_number("0.5", 0.5));
    hl.set("Y", JsonValue::make_raw_number("1.0", 1.0));

    JsonValue hr = JsonValue::make_object();
    hr.set("X", JsonValue::make_raw_number("0.5", 0.5));
    hr.set("Y", JsonValue::make_raw_number("0.0", 0.0));

    JsonValue pt = JsonValue::make_object();
    pt.set("co", std::move(co));
    pt.set("handle_left", std::move(hl));
    pt.set("handle_right", std::move(hr));
    pt.set("handle_type", JsonValue::make_int(0));
    pt.set("interpolation", JsonValue::make_int(0));

    JsonValue points = JsonValue::make_array();
    points.as_array().push_back(std::move(pt));

    JsonValue prop = JsonValue::make_object();
    prop.set("Points", std::move(points));
    return prop;
}

JsonValue build_openshot_clip_from_file(const JsonValue& file_obj,
                                        const std::string& filename,
                                        std::int64_t layer_num,
                                        double position_sec,
                                        double start_sec,
                                        bool snap_to_fps,
                                        std::set<std::string>& used_ids,
                                        double explicit_end_sec = -1.0) {
    const double duration = file_obj.find("duration") ? file_obj.find("duration")->as_double(0.0) : 0.0;
    const std::string file_id = file_obj.find("id") ? file_obj.find("id")->as_string() : "";
    const std::string image = file_obj.find("image") ? file_obj.find("image")->as_string() : "";

    JsonValue reader = file_obj;
    reader.erase("image");

    JsonValue wave_color = JsonValue::make_object();
    wave_color.set("alpha", make_openshot_keyframe(255.0));
    wave_color.set("blue", make_openshot_keyframe(255.0));
    wave_color.set("green", make_openshot_keyframe(123.0));
    wave_color.set("red", make_openshot_keyframe(0.0));

    JsonValue clip = JsonValue::make_object();
    clip.set("alpha", make_openshot_keyframe(1.0));
    clip.set("anchor", JsonValue::make_int(0));
    clip.set("channel_filter", make_openshot_keyframe(-1.0));
    clip.set("channel_mapping", make_openshot_keyframe(-1.0));
    clip.set("display", JsonValue::make_int(0));
    if (const JsonValue* dur_val = file_obj.find("duration"); dur_val && dur_val->is_number()) {
        clip.set("duration", *dur_val);
    } else {
        clip.set("duration", JsonValue::make_number(duration, 6));
    }
    clip.set("effects", JsonValue::make_array());
    if (explicit_end_sec > 0.0) {
        clip.set("end", make_time_json(explicit_end_sec, snap_to_fps));
    } else if (const JsonValue* dur_val = file_obj.find("duration"); dur_val && dur_val->is_number()) {
        clip.set("end", *dur_val);
    } else {
        clip.set("end", JsonValue::make_number(duration, 6));
    }
    clip.set("gravity", JsonValue::make_int(4));
    clip.set("has_audio", make_openshot_keyframe(-1.0));
    clip.set("has_video", make_openshot_keyframe(-1.0));
    clip.set("id", JsonValue::make_string(generate_openshot_id(used_ids)));
    clip.set("layer", JsonValue::make_int(layer_num));
    clip.set("location_x", make_openshot_keyframe(0.0));
    clip.set("location_y", make_openshot_keyframe(0.0));
    clip.set("mixing", JsonValue::make_int(0));
    clip.set("origin_x", make_openshot_keyframe(0.5));
    clip.set("origin_y", make_openshot_keyframe(0.5));
    clip.set("parentObjectId", JsonValue::make_string(""));
    clip.set("perspective_c1_x", make_openshot_keyframe(-1.0));
    clip.set("perspective_c1_y", make_openshot_keyframe(-1.0));
    clip.set("perspective_c2_x", make_openshot_keyframe(-1.0));
    clip.set("perspective_c2_y", make_openshot_keyframe(-1.0));
    clip.set("perspective_c3_x", make_openshot_keyframe(-1.0));
    clip.set("perspective_c3_y", make_openshot_keyframe(-1.0));
    clip.set("perspective_c4_x", make_openshot_keyframe(-1.0));
    clip.set("perspective_c4_y", make_openshot_keyframe(-1.0));
    clip.set("position", make_time_json(position_sec, snap_to_fps));
    clip.set("reader", std::move(reader));
    clip.set("rotation", make_openshot_keyframe(0.0));
    clip.set("scale", JsonValue::make_int(1));
    clip.set("scale_x", make_openshot_keyframe(1.0));
    clip.set("scale_y", make_openshot_keyframe(1.0));
    clip.set("shear_x", make_openshot_keyframe(0.0));
    clip.set("shear_y", make_openshot_keyframe(0.0));
    clip.set("start", make_time_json(start_sec, snap_to_fps));
    clip.set("time", make_openshot_keyframe(1.0));
    clip.set("volume", make_openshot_keyframe(1.0));
    clip.set("wave_color", std::move(wave_color));
    clip.set("waveform", JsonValue::make_bool(false));
    clip.set("file_id", JsonValue::make_string(file_id));
    clip.set("title", JsonValue::make_string(filename));
    if (!image.empty()) {
        clip.set("image", JsonValue::make_string(image));
    }
    return clip;
}

}

std::vector<fs::path> OpenShotProject::list_projects(const fs::path& openshot_dir) {
    std::vector<fs::path> projects;
    std::error_code ec;
    if (!fs::exists(openshot_dir, ec) || !fs::is_directory(openshot_dir, ec)) {
        return projects;
    }
    for (const auto& entry : fs::directory_iterator(openshot_dir, ec)) {
        if (!entry.is_regular_file(ec)) {
            continue;
        }
        const std::string ext = to_lower_ascii(path_to_utf8(entry.path().extension()));
        if (ext == ".osp") {
            projects.push_back(entry.path());
        }
    }
    std::sort(projects.begin(), projects.end(), [](const fs::path& a, const fs::path& b) {
        return to_lower_ascii(path_to_utf8(a.filename())) <
               to_lower_ascii(path_to_utf8(b.filename()));
    });
    return projects;
}

bool OpenShotProject::load_and_validate(const fs::path& osp_path,
                                        const SyncReport& report,
                                        OpenShotValidationResult& out) {
    out = OpenShotValidationResult{};
    out.osp_path = osp_path;
    loaded_ = false;
    validated_ = false;

    std::ifstream in(osp_path, std::ios::binary);
    if (!in.is_open()) {
        out.error_message = "No se pudo abrir el archivo .osp: " + path_to_utf8(osp_path);
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string content = ss.str();

    std::string parse_err;
    if (!JsonValue::parse(content, root_, parse_err)) {
        out.error_message = "El archivo .osp no contiene JSON valido: " + parse_err;
        return false;
    }
    out.file_loaded = true;

    if (!root_.is_object()) {
        out.error_message = "Estructura raiz del .osp invalida (se esperaba un objeto JSON).";
        return false;
    }

    const JsonValue* files_val = root_.find("files");
    const JsonValue* clips_val = root_.find("clips");
    const JsonValue* fps_val = root_.find("fps");

    if (!files_val || !files_val->is_array()) {
        out.error_message = "El proyecto .osp no contiene la seccion 'files'.";
        return false;
    }
    if (!clips_val || !clips_val->is_array()) {
        out.error_message = "El proyecto .osp no contiene la seccion 'clips'.";
        return false;
    }
    if (!fps_val || !fps_val->is_object() ||
        !fps_val->find("num") || !fps_val->find("den") ||
        fps_val->find("den")->as_double(0.0) <= 0.0) {
        out.error_message = "El proyecto .osp no contiene configuracion valida de 'fps'.";
        return false;
    }

    out.fps_num = static_cast<int>(fps_val->find("num")->as_int64(30));
    out.fps_den = static_cast<int>(fps_val->find("den")->as_int64(1));
    out.project_fps = static_cast<double>(out.fps_num) / static_cast<double>(out.fps_den);
    project_fps_ = out.project_fps;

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
            const bool meta_ok = has_valid_openshot_media_metadata(f);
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
            meta_ok = has_valid_openshot_media_metadata(*reader);
        }
        const std::string fid = c.find("file_id") ? c.find("file_id")->as_string() : "";
        if (raw_path.empty() && !fid.empty()) {
            auto it = files_by_id.find(fid);
            if (it != files_by_id.end() && it->second->find("path")) {
                raw_path = it->second->find("path")->as_string();
                meta_ok = has_valid_openshot_media_metadata(*it->second);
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

OpenShotSyncSummary OpenShotProject::apply_sync_and_save(const SyncReport& report,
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
        if (match && has_valid_openshot_media_metadata(f)) {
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
            meta_ok = has_valid_openshot_media_metadata(*reader);
        }
        const std::string fid = clip.find("file_id") ? clip.find("file_id")->as_string() : "";
        if (raw_path.empty() && !fid.empty()) {
            auto it = files_by_id.find(fid);
            if (it != files_by_id.end() && it->second->find("path")) {
                raw_path = it->second->find("path")->as_string();
                meta_ok = has_valid_openshot_media_metadata(*it->second);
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
            new_pos = quantize_time_sec(match->timeline_offset_ms / 1000.0,
                                        project_fps_,
                                        options.snap_to_fps);
            new_start = 0.0;
        } else {
            new_pos = 0.0;
            new_start = quantize_time_sec((-match->timeline_offset_ms) / 1000.0,
                                          project_fps_,
                                          options.snap_to_fps);
            if (clip_end > 0.001 && new_start >= clip_end) {
                new_start = std::max(0.0, clip_end - 0.001);
            }
        }

        clip.set("position", make_time_json(new_pos, options.snap_to_fps));
        clip.set("start", make_time_json(new_start, options.snap_to_fps));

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
            const std::int64_t next_num = (max_layer_num > 0 ? max_layer_num : 0) + 1000000;
            max_layer_num = next_num;
            existing_layers.insert(next_num);
            occupied_layers.insert(next_num);

            JsonValue layer = JsonValue::make_object();
            layer.set("id", JsonValue::make_string(generate_openshot_id(used_ids)));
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
                new_pos = quantize_time_sec(t.timeline_offset_ms / 1000.0,
                                            project_fps_,
                                            options.snap_to_fps);
                new_start = 0.0;
            } else {
                new_pos = 0.0;
                new_start = quantize_time_sec((-t.timeline_offset_ms) / 1000.0,
                                              project_fps_,
                                              options.snap_to_fps);
                if (dur > 0.001 && new_start >= dur) {
                    new_start = std::max(0.0, dur - 0.001);
                }
            }

            const std::int64_t layer_num = allocate_free_layer();
            JsonValue new_clip = build_openshot_clip_from_file(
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

    if (!save_to_disk(options.create_backup, summary.backup_path, summary.error_message)) {
        return summary;
    }

    summary.ok = true;
    return summary;
}

bool natural_alphanumeric_less(std::string_view a, std::string_view b) {
    auto is_digit = [](char c) { return c >= '0' && c <= '9'; };
    auto to_low = [](char c) -> char {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    };

    std::size_t ia = 0;
    std::size_t ib = 0;

    while (ia < a.size() && ib < b.size()) {
        if (is_digit(a[ia]) && is_digit(b[ib])) {
            const std::size_t start_a = ia;
            const std::size_t start_b = ib;
            while (ia < a.size() && is_digit(a[ia])) ++ia;
            while (ib < b.size() && is_digit(b[ib])) ++ib;

            std::size_t nz_a = start_a;
            while (nz_a < ia && a[nz_a] == '0') ++nz_a;
            std::size_t nz_b = start_b;
            while (nz_b < ib && b[nz_b] == '0') ++nz_b;

            const std::size_t len_a = ia - nz_a;
            const std::size_t len_b = ib - nz_b;
            if (len_a != len_b) {
                return len_a < len_b;
            }
            for (std::size_t k = 0; k < len_a; ++k) {
                if (a[nz_a + k] != b[nz_b + k]) {
                    return a[nz_a + k] < b[nz_b + k];
                }
            }
            continue;
        }

        const char ca = to_low(a[ia]);
        const char cb = to_low(b[ib]);
        if (ca != cb) {
            return ca < cb;
        }
        ++ia;
        ++ib;
    }

    if (ia != a.size() || ib != b.size()) {
        return ia == a.size();
    }
    return a < b;
}

namespace {

std::string canonical_lower_path(const fs::path& p) {
    std::error_code ec;
    const fs::path canon = fs::weakly_canonical(p, ec);
    return to_lower_ascii(normalize_slashes(path_to_utf8(ec ? p : canon)));
}

int match_ordenar_item_index(const fs::path& osp_dir,
                             const std::string& osp_raw_path,
                             const std::vector<OrdenarMediaItem>& items,
                             const std::vector<std::string>& item_canonical_lowers) {
    if (osp_raw_path.empty()) {
        return -1;
    }
    const std::string norm_lower = to_lower_ascii(normalize_slashes(osp_raw_path));
    fs::path raw_fs = utf8_to_path(osp_raw_path);
    fs::path resolved = raw_fs.is_absolute() ? raw_fs : (osp_dir / raw_fs);
    const std::string resolved_lower = canonical_lower_path(resolved);

    for (std::size_t i = 0; i < items.size(); ++i) {
        if (!item_canonical_lowers[i].empty() && resolved_lower == item_canonical_lowers[i]) {
            return static_cast<int>(i);
        }
    }

    for (std::size_t i = 0; i < items.size(); ++i) {
        const std::string expected_suffix = "ordenar/" + to_lower_ascii(items[i].filename);
        if (norm_lower.size() >= expected_suffix.size() &&
            norm_lower.compare(norm_lower.size() - expected_suffix.size(),
                               expected_suffix.size(),
                               expected_suffix) == 0) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

JsonValue build_openshot_file_from_ordenar_item(const OrdenarMediaItem& item,
                                                const fs::path& osp_dir,
                                                std::set<std::string>& used_ids) {
    std::error_code ec;
    const fs::path canon_file = fs::weakly_canonical(item.file_path, ec);
    const fs::path target_file = ec ? item.file_path : canon_file;
    ec.clear();
    const fs::path canon_dir = fs::weakly_canonical(osp_dir, ec);
    const fs::path base_dir = ec ? osp_dir : canon_dir;
    ec.clear();
    const fs::path rel = fs::relative(target_file, base_dir, ec);
    const std::string osp_path_str =
        (!ec && !rel.empty()) ? normalize_slashes(path_to_utf8(rel))
                              : normalize_slashes(path_to_utf8(target_file));

    const int w = std::max(1, item.width);
    const int h = std::max(1, item.height);
    const int g = std::max(1, std::gcd(w, h));
    const int fps_num = item.fps_num > 0 ? item.fps_num : (item.is_image ? 30 : 30);
    const int fps_den = item.fps_den > 0 ? item.fps_den : 1;

    JsonValue audio_tb = JsonValue::make_object();
    audio_tb.set("den", JsonValue::make_int(item.has_audio && item.sample_rate > 0 ? item.sample_rate : 1));
    audio_tb.set("num", JsonValue::make_int(1));

    JsonValue display_ratio = JsonValue::make_object();
    display_ratio.set("den", JsonValue::make_int(h / g));
    display_ratio.set("num", JsonValue::make_int(w / g));

    JsonValue fps = JsonValue::make_object();
    fps.set("den", JsonValue::make_int(fps_den));
    fps.set("num", JsonValue::make_int(fps_num));

    JsonValue pixel_ratio = JsonValue::make_object();
    pixel_ratio.set("den", JsonValue::make_int(1));
    pixel_ratio.set("num", JsonValue::make_int(1));

    JsonValue video_tb = JsonValue::make_object();
    video_tb.set("den", JsonValue::make_int(fps_num));
    video_tb.set("num", JsonValue::make_int(fps_den));

    const std::string file_id = generate_openshot_id(used_ids);

    JsonValue f = JsonValue::make_object();
    f.set("acodec", JsonValue::make_string(item.acodec));
    f.set("audio_bit_rate", JsonValue::make_int(item.audio_bit_rate));
    f.set("audio_stream_index", JsonValue::make_int(item.has_audio ? 1 : -1));
    f.set("audio_timebase", std::move(audio_tb));
    f.set("channel_layout", JsonValue::make_int(item.has_audio ? (item.channels == 1 ? 4 : 3) : 4));
    f.set("channels", JsonValue::make_int(item.has_audio ? item.channels : 0));
    f.set("display_ratio", std::move(display_ratio));
    if (item.is_image) {
        f.set("duration", JsonValue::make_raw_number("3600.0", 3600.0));
    } else {
        f.set("duration", JsonValue::make_number(item.duration_seconds, 6));
    }
    f.set("file_size", JsonValue::make_string(std::to_string(item.file_size)));
    f.set("fps", std::move(fps));
    f.set("has_audio", JsonValue::make_bool(item.has_audio));
    f.set("has_single_image", JsonValue::make_bool(item.is_image));
    f.set("has_video", JsonValue::make_bool(item.has_video));
    f.set("height", JsonValue::make_int(item.has_video ? h : 0));
    f.set("interlaced_frame", JsonValue::make_bool(false));
    f.set("metadata", JsonValue::make_object());
    f.set("path", JsonValue::make_string(osp_path_str));
    f.set("pixel_format", JsonValue::make_int(item.use_qt_image_reader ? -1 : 0));
    f.set("pixel_ratio", std::move(pixel_ratio));
    f.set("sample_rate", JsonValue::make_int(item.has_audio ? item.sample_rate : 0));
    f.set("top_field_first", JsonValue::make_bool(true));
    f.set("type", JsonValue::make_string(item.use_qt_image_reader ? "QtImageReader" : "FFmpegReader"));
    f.set("vcodec", JsonValue::make_string(item.vcodec));
    f.set("video_bit_rate", JsonValue::make_int(item.video_bit_rate));
    if (item.is_image && item.use_qt_image_reader) {
        f.set("video_length", JsonValue::make_string("108000"));
        f.set("video_stream_index", JsonValue::make_int(-1));
    } else if (item.is_image) {
        f.set("video_length", JsonValue::make_string("1"));
        f.set("video_stream_index", JsonValue::make_int(0));
    } else {
        const std::int64_t est_frames = std::max<std::int64_t>(
            1, static_cast<std::int64_t>(std::llround(item.duration_seconds * fps_num / fps_den)));
        f.set("video_length", JsonValue::make_string(std::to_string(est_frames)));
        f.set("video_stream_index", JsonValue::make_int(item.has_video ? 0 : -1));
    }
    f.set("video_timebase", std::move(video_tb));
    f.set("width", JsonValue::make_int(item.has_video ? w : 0));
    f.set("media_type", JsonValue::make_string(item.media_type));
    f.set("id", JsonValue::make_string(file_id));
    return f;
}

}

bool OpenShotProject::save_to_disk(bool create_backup,
                                   fs::path& out_backup_path,
                                   std::string& out_error) const {
    std::error_code ec;
    if (create_backup) {
        fs::path bak_path = osp_path_;
        bak_path += ".bak";
        fs::copy_file(osp_path_, bak_path, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            out_error =
                "No se pudo crear el respaldo previo (" + path_to_utf8(bak_path) + "): " + ec.message();
            return false;
        }
        out_backup_path = bak_path;
    }

    fs::path tmp_path = osp_path_;
    tmp_path += ".tmp";
    {
        std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            out_error =
                "No se pudo crear archivo temporal para guardar: " + path_to_utf8(tmp_path);
            return false;
        }
        const std::string serialized = root_.dump(1);
        out.write(serialized.data(), static_cast<std::streamsize>(serialized.size()));
        out.flush();
        if (!out.good()) {
            out_error = "Error escribiendo el archivo .osp modificado.";
            return false;
        }
    }

    fs::rename(tmp_path, osp_path_, ec);
    if (ec) {
        ec.clear();
        fs::copy_file(tmp_path, osp_path_, fs::copy_options::overwrite_existing, ec);
        std::error_code rm_ec;
        fs::remove(tmp_path, rm_ec);
        if (ec) {
            out_error =
                "No se pudo reemplazar el archivo .osp original: " + ec.message();
            return false;
        }
    }
    return true;
}

bool OpenShotProject::load_for_ordenar(const fs::path& osp_path,
                                       const std::vector<OrdenarMediaItem>& items,
                                       OpenShotOrdenarValidation& out) {
    out = OpenShotOrdenarValidation{};
    out.osp_path = osp_path;
    loaded_ = false;
    validated_ = false;
    ordenar_ready_ = false;

    std::ifstream in(osp_path, std::ios::binary);
    if (!in.is_open()) {
        out.error_message = "No se pudo abrir el archivo .osp: " + path_to_utf8(osp_path);
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string content = ss.str();

    std::string parse_err;
    if (!JsonValue::parse(content, root_, parse_err)) {
        out.error_message = "El archivo .osp no contiene JSON valido: " + parse_err;
        return false;
    }
    out.file_loaded = true;

    if (!root_.is_object()) {
        out.error_message = "Estructura raiz del .osp invalida (se esperaba un objeto JSON).";
        return false;
    }

    const JsonValue* files_val = root_.find("files");
    const JsonValue* clips_val = root_.find("clips");
    const JsonValue* fps_val = root_.find("fps");

    if (!files_val || !files_val->is_array()) {
        out.error_message = "El proyecto .osp no contiene la seccion 'files'.";
        return false;
    }
    if (!clips_val || !clips_val->is_array()) {
        out.error_message = "El proyecto .osp no contiene la seccion 'clips'.";
        return false;
    }
    if (!fps_val || !fps_val->is_object() ||
        !fps_val->find("num") || !fps_val->find("den") ||
        fps_val->find("den")->as_double(0.0) <= 0.0) {
        out.error_message = "El proyecto .osp no contiene configuracion valida de 'fps'.";
        return false;
    }

    out.fps_num = static_cast<int>(fps_val->find("num")->as_int64(30));
    out.fps_den = static_cast<int>(fps_val->find("den")->as_int64(1));
    out.project_fps = static_cast<double>(out.fps_num) / static_cast<double>(out.fps_den);
    project_fps_ = out.project_fps;

    out.total_files_in_osp = static_cast<int>(files_val->as_array().size());
    out.total_clips_in_osp = static_cast<int>(clips_val->as_array().size());

    std::vector<std::string> canon_lowers;
    canon_lowers.reserve(items.size());
    for (const auto& item : items) {
        canon_lowers.push_back(canonical_lower_path(item.file_path));
    }

    const fs::path osp_dir = osp_path.parent_path();
    std::map<std::string, std::string> file_path_by_id;
    std::set<int> matched_file_indices;

    for (const auto& f : files_val->as_array()) {
        if (!f.is_object()) continue;
        const std::string fid = f.find("id") ? f.find("id")->as_string() : "";
        const std::string raw_path = f.find("path") ? f.find("path")->as_string() : "";
        if (!fid.empty()) {
            file_path_by_id[fid] = raw_path;
        }
        const int idx = match_ordenar_item_index(osp_dir, raw_path, items, canon_lowers);
        if (idx >= 0) {
            matched_file_indices.insert(idx);
        }
    }

    std::set<std::int64_t> existing_layers;
    std::int64_t max_layer = 0;
    if (const JsonValue* layers_val = root_.find("layers"); layers_val && layers_val->is_array()) {
        for (const auto& l : layers_val->as_array()) {
            if (!l.is_object()) continue;
            if (const JsonValue* nv = l.find("number"); nv && nv->is_number()) {
                const std::int64_t num = nv->as_int64(0);
                existing_layers.insert(num);
                max_layer = std::max(max_layer, num);
            }
        }
    }
    out.existing_layers.assign(existing_layers.begin(), existing_layers.end());

    std::set<std::int64_t> layers_occupied_by_other_clips;
    std::set<int> matched_clip_indices;
    for (const auto& c : clips_val->as_array()) {
        if (!c.is_object()) continue;
        std::string raw_path;
        if (const JsonValue* r = c.find("reader"); r && r->is_object() && r->find("path")) {
            raw_path = r->find("path")->as_string();
        }
        if (raw_path.empty() && c.find("file_id")) {
            auto it = file_path_by_id.find(c.find("file_id")->as_string());
            if (it != file_path_by_id.end()) {
                raw_path = it->second;
            }
        }
        const int idx = match_ordenar_item_index(osp_dir, raw_path, items, canon_lowers);
        if (idx >= 0) {
            matched_clip_indices.insert(idx);
        } else {
            ++out.other_clips_protected;
            if (const JsonValue* lv = c.find("layer"); lv && lv->is_number()) {
                layers_occupied_by_other_clips.insert(lv->as_int64(0));
            }
        }
    }

    out.existing_ordenar_files = static_cast<int>(matched_file_indices.size());
    out.existing_ordenar_clips = static_cast<int>(matched_clip_indices.size());
    out.new_files_to_import = static_cast<int>(items.size()) - out.existing_ordenar_files;

    bool found_free = false;
    for (auto it = existing_layers.rbegin(); it != existing_layers.rend(); ++it) {
        if (layers_occupied_by_other_clips.count(*it) == 0) {
            out.suggested_layer = *it;
            out.suggested_layer_is_new = false;
            found_free = true;
            break;
        }
    }
    if (!found_free) {
        out.suggested_layer = (max_layer > 0 ? max_layer : 0) + 1000000;
        out.suggested_layer_is_new = true;
    }

    osp_path_ = osp_path;
    loaded_ = true;
    ordenar_ready_ = true;
    out.is_valid = true;
    return true;
}

OpenShotOrdenarSummary OpenShotProject::arrange_ordenar_and_save(
    const std::vector<OrdenarMediaItem>& items,
    const OpenShotOrdenarOptions& options) {
    OpenShotOrdenarSummary summary;
    summary.osp_path = osp_path_;

    if (!loaded_ || !ordenar_ready_) {
        summary.error_message = "El proyecto .osp no ha sido cargado para ordenar.";
        return summary;
    }

    JsonValue* files_val = root_.find("files");
    JsonValue* clips_val = root_.find("clips");
    if (!files_val || !files_val->is_array() || !clips_val || !clips_val->is_array()) {
        summary.error_message = "Estructura interna del .osp invalida.";
        return summary;
    }

    std::vector<OrdenarMediaItem> sorted_items = items;
    std::sort(sorted_items.begin(), sorted_items.end(),
              [](const OrdenarMediaItem& a, const OrdenarMediaItem& b) {
                  return natural_alphanumeric_less(a.filename, b.filename);
              });

    std::vector<std::string> canon_lowers;
    canon_lowers.reserve(sorted_items.size());
    for (const auto& item : sorted_items) {
        canon_lowers.push_back(canonical_lower_path(item.file_path));
    }

    const fs::path osp_dir = osp_path_.parent_path();

    std::set<std::string> used_ids;
    std::map<std::string, std::string> file_path_by_id;
    std::map<int, std::size_t> file_index_for_item;

    auto& files_arr = files_val->as_array();
    for (std::size_t fi = 0; fi < files_arr.size(); ++fi) {
        const auto& f = files_arr[fi];
        if (!f.is_object()) continue;
        const std::string fid = f.find("id") ? f.find("id")->as_string() : "";
        const std::string raw_path = f.find("path") ? f.find("path")->as_string() : "";
        if (!fid.empty()) {
            used_ids.insert(fid);
            file_path_by_id[fid] = raw_path;
        }
        const int idx = match_ordenar_item_index(osp_dir, raw_path, sorted_items, canon_lowers);
        if (idx >= 0 && file_index_for_item.count(idx) == 0) {
            file_index_for_item[idx] = fi;
        }
    }

    JsonValue* layers_val = root_.find("layers");
    if (!layers_val || !layers_val->is_array()) {
        root_.set("layers", JsonValue::make_array());
        layers_val = root_.find("layers");
    }

    std::set<std::int64_t> existing_layers;
    std::int64_t max_layer = 0;
    for (const auto& l : layers_val->as_array()) {
        if (!l.is_object()) continue;
        if (const JsonValue* idv = l.find("id"); idv && idv->is_string()) {
            used_ids.insert(idv->as_string());
        }
        if (const JsonValue* nv = l.find("number"); nv && nv->is_number()) {
            const std::int64_t num = nv->as_int64(0);
            existing_layers.insert(num);
            max_layer = std::max(max_layer, num);
        }
    }

    auto& clips_arr = clips_val->as_array();
    std::set<std::int64_t> layers_occupied_by_other;
    std::map<int, std::size_t> existing_clip_index_for_item;

    for (std::size_t ci = 0; ci < clips_arr.size(); ++ci) {
        const auto& c = clips_arr[ci];
        if (!c.is_object()) continue;
        if (const JsonValue* cid = c.find("id"); cid && cid->is_string()) {
            used_ids.insert(cid->as_string());
        }
        std::string raw_path;
        if (const JsonValue* r = c.find("reader"); r && r->is_object() && r->find("path")) {
            raw_path = r->find("path")->as_string();
        }
        if (raw_path.empty() && c.find("file_id")) {
            auto it = file_path_by_id.find(c.find("file_id")->as_string());
            if (it != file_path_by_id.end()) {
                raw_path = it->second;
            }
        }
        const int idx = match_ordenar_item_index(osp_dir, raw_path, sorted_items, canon_lowers);
        if (idx >= 0 && existing_clip_index_for_item.count(idx) == 0) {
            existing_clip_index_for_item[idx] = ci;
        } else {
            ++summary.other_clips_untouched;
            if (const JsonValue* lv = c.find("layer"); lv && lv->is_number()) {
                layers_occupied_by_other.insert(lv->as_int64(0));
            }
        }
    }

    std::int64_t chosen_layer = options.target_layer;
    if (chosen_layer <= 0) {
        bool found_free = false;
        for (auto it = existing_layers.rbegin(); it != existing_layers.rend(); ++it) {
            if (layers_occupied_by_other.count(*it) == 0) {
                chosen_layer = *it;
                found_free = true;
                break;
            }
        }
        if (!found_free) {
            chosen_layer = (max_layer > 0 ? max_layer : 0) + 1000000;
        }
    }

    if (existing_layers.count(chosen_layer) == 0) {
        JsonValue layer = JsonValue::make_object();
        layer.set("id", JsonValue::make_string(generate_openshot_id(used_ids)));
        layer.set("label", JsonValue::make_string(""));
        layer.set("number", JsonValue::make_int(chosen_layer));
        layer.set("y", JsonValue::make_int(0));
        layer.set("lock", JsonValue::make_bool(false));
        layers_val->as_array().push_back(std::move(layer));
        summary.layer_created = true;
    }
    summary.used_layer = chosen_layer;

    const double image_dur = (options.image_duration_sec > 0.0) ? options.image_duration_sec : 10.0;
    double cursor_sec = 0.0;

    for (std::size_t i = 0; i < sorted_items.size(); ++i) {
        const auto& item = sorted_items[i];
        const int item_idx = static_cast<int>(i);

        std::size_t fi = 0;
        if (auto fit = file_index_for_item.find(item_idx); fit != file_index_for_item.end()) {
            fi = fit->second;
        } else {
            JsonValue new_file = build_openshot_file_from_ordenar_item(item, osp_dir, used_ids);
            files_arr.push_back(std::move(new_file));
            fi = files_arr.size() - 1;
            file_index_for_item[item_idx] = fi;
            ++summary.files_added;
        }

        const JsonValue& file_obj = files_arr[fi];
        const double file_dur =
            file_obj.find("duration") ? file_obj.find("duration")->as_double(item.duration_seconds)
                                      : item.duration_seconds;
        const double clip_end = item.is_image ? image_dur : std::max(0.001, file_dur);
        const double pos_sec = quantize_time_sec(cursor_sec, project_fps_, options.snap_to_fps);
        const double q_end = quantize_time_sec(clip_end, project_fps_, options.snap_to_fps);

        OpenShotOrdenarItemChange ch;
        ch.filename = item.filename;
        ch.media_type = item.media_type;
        ch.layer = chosen_layer;
        ch.position_sec = pos_sec;
        ch.start_sec = 0.0;
        ch.end_sec = q_end;

        if (auto cit = existing_clip_index_for_item.find(item_idx);
            cit != existing_clip_index_for_item.end()) {
            JsonValue& existing_clip = clips_arr[cit->second];
            existing_clip.set("layer", JsonValue::make_int(chosen_layer));
            existing_clip.set("position", make_time_json(pos_sec, options.snap_to_fps));
            existing_clip.set("start", JsonValue::make_int(0));
            if (item.is_image) {
                existing_clip.set("end", make_time_json(q_end, options.snap_to_fps));
            }
            ch.action = "MOVED";
            ch.clip_id = existing_clip.find("id") ? existing_clip.find("id")->as_string() : "";
            ++summary.clips_moved;
        } else {
            JsonValue new_clip = build_openshot_clip_from_file(
                file_obj, item.filename, chosen_layer, pos_sec, 0.0, options.snap_to_fps, used_ids,
                item.is_image ? q_end : -1.0);
            ch.action = "ADDED";
            ch.clip_id = new_clip.find("id") ? new_clip.find("id")->as_string() : "";
            clips_arr.push_back(std::move(new_clip));
            ++summary.clips_added;
        }

        summary.changes.push_back(std::move(ch));
        cursor_sec = pos_sec + q_end;
    }

    summary.total_timeline_sec = cursor_sec;

    if (JsonValue* proj_dur = root_.find("duration"); proj_dur && proj_dur->is_number()) {
        if (cursor_sec > proj_dur->as_double(0.0)) {
            root_.set("duration", JsonValue::make_int(static_cast<std::int64_t>(
                                      std::ceil(cursor_sec + 10.0))));
        }
    }

    if (!save_to_disk(options.create_backup, summary.backup_path, summary.error_message)) {
        return summary;
    }

    summary.ok = true;
    return summary;
}

}
