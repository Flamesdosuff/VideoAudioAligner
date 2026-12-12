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
 * Declaracion de opciones de linea de comandos, texto de ayuda y resolucion de rutas por defecto.
 */

#pragma once

#include "openshot_ordenar.hpp"
#include "openshot_sync.hpp"
#include "types.hpp"

#include <filesystem>
#include <string>

namespace vaa {

struct CliOptions {
    std::string mode;
    std::filesystem::path input_root = "inputsvideos";
    std::filesystem::path output_dir = "FilesOutput";
    std::filesystem::path ordenar_dir = "ordenar";
    bool input_root_explicit = false;
    bool output_dir_explicit = false;
    bool ordenar_dir_explicit = false;
    std::string report_format = "both";
    DetectorConfig detector;

    std::filesystem::path openshot_dir;
    std::filesystem::path osp_file_explicit;
    bool enable_openshot = true;
    OpenShotSyncOptions openshot_sync;

    OpenShotOrdenarOptions ordenar_opts;
    bool image_duration_explicit = false;
    bool target_track_explicit = false;

    bool show_help = false;
};

std::filesystem::path default_openshot_dir();
void print_help(const char* prog_name);
bool parse_cli(int argc, char* argv[], CliOptions& opts);
void resolve_default_paths(CliOptions& opts);

}
