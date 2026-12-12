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
 * Declaracion del secuenciador OpenShot (.osp) para el modo Ordenar:
 * ordena alfanumericamente los archivos de ordenar/ y los coloca en un solo layer.
 */

#pragma once

#include "json_value.hpp"
#include "types.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace vaa {

struct OpenShotOrdenarOptions {
    double image_duration_sec = 10.0;
    std::int64_t target_track = 0;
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

    std::int64_t suggested_track = 1;
    std::int64_t suggested_layer = 1000000;
    bool suggested_layer_is_new = false;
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

    std::int64_t used_track = 0;
    std::int64_t used_layer = 0;
    bool layer_created = false;
    int files_added = 0;
    int clips_added = 0;
    int clips_moved = 0;
    int other_clips_untouched = 0;
    double total_timeline_sec = 0.0;
    std::vector<OpenShotOrdenarItemChange> changes;
};

class OpenShotOrdenar {
public:
    bool load_and_inspect(const std::filesystem::path& osp_path,
                          const std::vector<OrdenarMediaItem>& items,
                          OpenShotOrdenarValidation& out_validation);

    OpenShotOrdenarSummary arrange_and_save(const std::vector<OrdenarMediaItem>& items,
                                            const OpenShotOrdenarOptions& options);

private:
    std::filesystem::path osp_path_;
    JsonValue root_;
    double project_fps_ = 30.0;
    bool ready_ = false;
};

}
