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
 * Utilidades compartidas para proyectos OpenShot (.osp): busqueda de archivos,
 * orden alfanumerico natural, conversion de numero de layer, construccion de clips y guardado seguro.
 */

#pragma once

#include "json_value.hpp"
#include "types.hpp"

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace vaa::openshot {

constexpr std::int64_t kLayerStep = 1000000;

std::string to_lower_ascii(std::string s);
std::string path_to_utf8(const std::filesystem::path& p);
std::filesystem::path utf8_to_path(std::string_view utf8);
std::string normalize_slashes(std::string s);
std::string canonical_lower_path(const std::filesystem::path& p);

bool natural_alphanumeric_less(std::string_view a, std::string_view b);

std::int64_t track_number_to_layer(std::int64_t track_or_layer);
std::int64_t layer_to_track_number(std::int64_t openshot_layer);

std::vector<std::filesystem::path> list_osp_projects(const std::filesystem::path& openshot_dir);

bool load_osp_root(const std::filesystem::path& osp_path,
                   JsonValue& out_root,
                   int& out_fps_num,
                   int& out_fps_den,
                   double& out_fps,
                   std::string& out_error);

bool save_osp_root(const std::filesystem::path& osp_path,
                   const JsonValue& root,
                   bool create_backup,
                   std::filesystem::path& out_backup_path,
                   std::string& out_error);

bool has_valid_media_metadata(const JsonValue& media_obj);

double quantize_time_sec(double seconds, double project_fps, bool snap_to_fps);
JsonValue make_time_json(double seconds, bool snap_to_fps);

std::string generate_id(std::set<std::string>& used_ids);
JsonValue make_keyframe(double y_val);

JsonValue build_file_entry(const OrdenarMediaItem& item,
                           const std::filesystem::path& osp_dir,
                           std::set<std::string>& used_ids);

JsonValue build_clip_entry(const JsonValue& file_obj,
                           const std::string& filename,
                           std::int64_t layer_num,
                           double position_sec,
                           double start_sec,
                           bool snap_to_fps,
                           std::set<std::string>& used_ids,
                           double explicit_end_sec = -1.0);

}
