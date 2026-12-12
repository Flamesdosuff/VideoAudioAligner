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
 * Declaracion de la integracion con OpenShot (.osp): busqueda de proyectos,
 * validacion de rutas de inputsvideos y sincronizacion segura del timeline.
 */

#pragma once

#include "json_value.hpp"
#include "types.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace vaa {

bool natural_alphanumeric_less(std::string_view a, std::string_view b);

struct OpenShotSyncOptions {
    bool snap_to_fps = false;
    bool insert_unplaced_files = true;
    bool create_backup = true;
};

struct OpenShotMatchedAsset {
    std::string role;
    std::string filename;
    std::string osp_path_str;
    std::string file_id;
    int existing_clip_count = 0;
    bool has_valid_metadata = false;
};

struct OpenShotProtectedAsset {
    std::string osp_path_str;
    std::string media_type;
    std::string source;
};

struct OpenShotValidationResult {
    bool file_loaded = false;
    bool is_valid = false;
    std::string error_message;

    std::filesystem::path osp_path;
    int fps_num = 0;
    int fps_den = 1;
    double project_fps = 0.0;

    int total_files_in_osp = 0;
    int total_clips_in_osp = 0;

    bool primary_found = false;
    int matched_secondary_count = 0;
    int expected_secondary_count = 0;

    std::vector<OpenShotMatchedAsset> matched_assets;
    std::vector<OpenShotProtectedAsset> protected_assets;
    std::vector<std::string> missing_from_osp;
    std::vector<std::string> warnings;
};

struct OpenShotClipChange {
    std::string action;
    std::string role;
    std::string filename;
    std::string clip_id;
    std::int64_t layer = 0;
    double old_position_sec = 0.0;
    double new_position_sec = 0.0;
    double old_start_sec = 0.0;
    double new_start_sec = 0.0;
    double target_offset_ms = 0.0;
};

struct OpenShotSyncSummary {
    bool ok = false;
    std::string error_message;
    std::filesystem::path osp_path;
    std::filesystem::path backup_path;

    int clips_moved = 0;
    int clips_added = 0;
    int layers_added = 0;
    int protected_clips_untouched = 0;
    std::vector<OpenShotClipChange> changes;
};

struct OpenShotOrdenarOptions {
    double image_duration_sec = 10.0;
    std::int64_t target_layer = 0;
    bool snap_to_fps = false;
    bool create_backup = true;
};

struct OpenShotOrdenarValidation {
    bool file_loaded = false;
    bool is_valid = false;
    std::string error_message;

    std::filesystem::path osp_path;
    int fps_num = 0;
    int fps_den = 1;
    double project_fps = 0.0;

    int total_files_in_osp = 0;
    int total_clips_in_osp = 0;
    int existing_ordenar_files = 0;
    int existing_ordenar_clips = 0;
    int new_files_to_import = 0;
    int other_clips_protected = 0;

    std::int64_t suggested_layer = 1000000;
    bool suggested_layer_is_new = false;
    std::vector<std::int64_t> existing_layers;
};

struct OpenShotOrdenarItemChange {
    std::string action;
    std::string filename;
    std::string media_type;
    std::string clip_id;
    std::int64_t layer = 0;
    double position_sec = 0.0;
    double start_sec = 0.0;
    double end_sec = 0.0;
};

struct OpenShotOrdenarSummary {
    bool ok = false;
    std::string error_message;
    std::filesystem::path osp_path;
    std::filesystem::path backup_path;

    std::int64_t used_layer = 0;
    bool layer_created = false;
    int files_added = 0;
    int clips_added = 0;
    int clips_moved = 0;
    int other_clips_untouched = 0;
    double total_timeline_sec = 0.0;
    std::vector<OpenShotOrdenarItemChange> changes;
};

class OpenShotProject {
public:
    static std::vector<std::filesystem::path> list_projects(
        const std::filesystem::path& openshot_dir);

    bool load_and_validate(const std::filesystem::path& osp_path,
                           const SyncReport& report,
                           OpenShotValidationResult& out_validation);

    OpenShotSyncSummary apply_sync_and_save(const SyncReport& report,
                                            const OpenShotSyncOptions& options);

    bool load_for_ordenar(const std::filesystem::path& osp_path,
                          const std::vector<OrdenarMediaItem>& items,
                          OpenShotOrdenarValidation& out_validation);

    OpenShotOrdenarSummary arrange_ordenar_and_save(const std::vector<OrdenarMediaItem>& items,
                                                    const OpenShotOrdenarOptions& options);

private:
    bool save_to_disk(bool create_backup,
                      std::filesystem::path& out_backup_path,
                      std::string& out_error) const;

    std::filesystem::path osp_path_;
    JsonValue root_;
    double project_fps_ = 30.0;
    bool loaded_ = false;
    bool validated_ = false;
    bool ordenar_ready_ = false;
};

}
