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
 * Implementacion del secuenciador OpenShot (.osp) para el modo Ordenar:
 * importa y acomoda todos los archivos alfanumericamente en un unico layer sin tocar clips externos.
 */

#include "openshot_ordenar.hpp"
#include "openshot_common.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace fs = std::filesystem;

namespace vaa {

namespace {

int match_ordenar_item_index(const fs::path& osp_dir,
                             const std::string& osp_raw_path,
                             const std::vector<OrdenarMediaItem>& items,
                             const std::vector<std::string>& item_canonical_lowers) {
    if (osp_raw_path.empty()) {
        return -1;
    }
    const std::string norm_lower =
        openshot::to_lower_ascii(openshot::normalize_slashes(osp_raw_path));
    fs::path raw_fs = openshot::utf8_to_path(osp_raw_path);
    fs::path resolved = raw_fs.is_absolute() ? raw_fs : (osp_dir / raw_fs);
    const std::string resolved_lower = openshot::canonical_lower_path(resolved);

    for (std::size_t i = 0; i < items.size(); ++i) {
        if (!item_canonical_lowers[i].empty() && resolved_lower == item_canonical_lowers[i]) {
            return static_cast<int>(i);
        }
    }

    for (std::size_t i = 0; i < items.size(); ++i) {
        const std::string expected_suffix =
            "ordenar/" + openshot::to_lower_ascii(items[i].filename);
        if (norm_lower.size() >= expected_suffix.size() &&
            norm_lower.compare(norm_lower.size() - expected_suffix.size(),
                               expected_suffix.size(),
                               expected_suffix) == 0) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

}

bool OpenShotOrdenar::load_and_inspect(const fs::path& osp_path,
                                       const std::vector<OrdenarMediaItem>& items,
                                       OpenShotOrdenarValidation& out) {
    out = OpenShotOrdenarValidation{};
    out.osp_path = osp_path;
    ready_ = false;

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

    std::vector<std::string> canon_lowers;
    canon_lowers.reserve(items.size());
    for (const auto& item : items) {
        canon_lowers.push_back(openshot::canonical_lower_path(item.file_path));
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

    std::set<std::int64_t> layers_occupied_by_other;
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
                layers_occupied_by_other.insert(lv->as_int64(0));
            }
        }
    }

    out.existing_ordenar_files = static_cast<int>(matched_file_indices.size());
    out.existing_ordenar_clips = static_cast<int>(matched_clip_indices.size());
    out.new_files_to_import = static_cast<int>(items.size()) - out.existing_ordenar_files;

    bool found_free = false;
    for (auto it = existing_layers.rbegin(); it != existing_layers.rend(); ++it) {
        if (layers_occupied_by_other.count(*it) == 0) {
            out.suggested_layer = *it;
            out.suggested_layer_is_new = false;
            found_free = true;
            break;
        }
    }
    if (!found_free) {
        out.suggested_layer = (max_layer > 0 ? max_layer : 0) + openshot::kLayerStep;
        out.suggested_layer_is_new = true;
    }
    out.suggested_track = openshot::layer_to_track_number(out.suggested_layer);

    osp_path_ = osp_path;
    ready_ = true;
    out.is_valid = true;
    return true;
}

OpenShotOrdenarSummary OpenShotOrdenar::arrange_and_save(
    const std::vector<OrdenarMediaItem>& items,
    const OpenShotOrdenarOptions& options) {
    OpenShotOrdenarSummary summary;
    summary.osp_path = osp_path_;

    if (!ready_) {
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
                  return openshot::natural_alphanumeric_less(a.filename, b.filename);
              });

    std::vector<std::string> canon_lowers;
    canon_lowers.reserve(sorted_items.size());
    for (const auto& item : sorted_items) {
        canon_lowers.push_back(openshot::canonical_lower_path(item.file_path));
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

    std::int64_t chosen_layer = openshot::track_number_to_layer(options.target_track);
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
            chosen_layer = (max_layer > 0 ? max_layer : 0) + openshot::kLayerStep;
        }
    }

    if (existing_layers.count(chosen_layer) == 0) {
        JsonValue layer = JsonValue::make_object();
        layer.set("id", JsonValue::make_string(openshot::generate_id(used_ids)));
        layer.set("label", JsonValue::make_string(""));
        layer.set("number", JsonValue::make_int(chosen_layer));
        layer.set("y", JsonValue::make_int(0));
        layer.set("lock", JsonValue::make_bool(false));
        layers_val->as_array().push_back(std::move(layer));
        summary.layer_created = true;
    }
    summary.used_layer = chosen_layer;
    summary.used_track = openshot::layer_to_track_number(chosen_layer);

    const double image_dur = (options.image_duration_sec > 0.0) ? options.image_duration_sec : 10.0;
    double cursor_sec = 0.0;

    for (std::size_t i = 0; i < sorted_items.size(); ++i) {
        const auto& item = sorted_items[i];
        const int item_idx = static_cast<int>(i);

        std::size_t fi = 0;
        if (auto fit = file_index_for_item.find(item_idx); fit != file_index_for_item.end()) {
            fi = fit->second;
        } else {
            JsonValue new_file = openshot::build_file_entry(item, osp_dir, used_ids);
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
        const double pos_sec = openshot::quantize_time_sec(cursor_sec, project_fps_, options.snap_to_fps);
        const double q_end = openshot::quantize_time_sec(clip_end, project_fps_, options.snap_to_fps);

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
            existing_clip.set("position", openshot::make_time_json(pos_sec, options.snap_to_fps));
            existing_clip.set("start", JsonValue::make_int(0));
            if (item.is_image) {
                existing_clip.set("end", openshot::make_time_json(q_end, options.snap_to_fps));
            }
            ch.action = "MOVED";
            ch.clip_id = existing_clip.find("id") ? existing_clip.find("id")->as_string() : "";
            ++summary.clips_moved;
        } else {
            JsonValue new_clip = openshot::build_clip_entry(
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

    if (!openshot::save_osp_root(osp_path_, root_, options.create_backup,
                                 summary.backup_path, summary.error_message)) {
        return summary;
    }

    summary.ok = true;
    return summary;
}

}
