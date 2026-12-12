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
 * Implementacion del flujo directo del modo Ordenar: selecciona proyecto .osp,
 * pide segundos por archivo y numero de layer (1, 2, 3...) y acomoda todo en orden alfanumerico.
 */

#include "mode_ordenar.hpp"
#include "console_ui.hpp"
#include "media_probe.hpp"
#include "openshot_common.hpp"
#include "openshot_ordenar.hpp"
#include "time_format.hpp"

#include <algorithm>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <set>
#include <vector>

namespace fs = std::filesystem;

namespace vaa {

namespace {

bool is_supported_ordenar_file(const fs::path& p) {
    if (!fs::is_regular_file(p)) {
        return false;
    }
    const std::string name = openshot::path_to_utf8(p.filename());
    if (name.empty() || name[0] == '.') {
        return false;
    }
    const std::string lower_name = openshot::to_lower_ascii(name);
    if (lower_name == "thumbs.db" || lower_name == "desktop.ini") {
        return false;
    }
    static const std::set<std::string> kExts = {
        ".png", ".jpg", ".jpeg", ".webp", ".bmp", ".gif", ".tif", ".tiff", ".svg",
        ".mp4", ".mov", ".mkv", ".avi", ".m4v", ".webm", ".mts", ".m2ts",
        ".mxf", ".mpg", ".mpeg", ".wmv", ".flv", ".ts",  ".3gp",
        ".wav", ".mp3", ".flac", ".aac", ".m4a", ".ogg", ".opus", ".aif", ".aiff", ".wma"
    };
    const std::string ext = openshot::to_lower_ascii(openshot::path_to_utf8(p.extension()));
    return kExts.count(ext) > 0;
}

std::vector<fs::path> collect_ordenar_files(const fs::path& dir) {
    std::vector<fs::path> files;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (entry.is_regular_file(ec) && is_supported_ordenar_file(entry.path())) {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end(), [](const fs::path& a, const fs::path& b) {
        return openshot::natural_alphanumeric_less(openshot::path_to_utf8(a.filename()),
                                                   openshot::path_to_utf8(b.filename()));
    });
    return files;
}

void print_ordenar_summary(const OpenShotOrdenarSummary& summary) {
    ui::print_separator('-');
    if (!summary.ok) {
        std::cerr << " [ERROR] No se pudo guardar el proyecto OpenShot: "
                  << summary.error_message << "\n";
        return;
    }
    std::cout << " [OK] Proyecto actualizado : " << openshot::path_to_utf8(summary.osp_path) << "\n";
    if (!summary.backup_path.empty()) {
        std::cout << " [OK] Respaldo creado      : " << openshot::path_to_utf8(summary.backup_path) << "\n";
    }
    std::cout << " Layer usado               : Layer " << summary.used_track
              << (summary.layer_created ? " (nuevo)" : "") << "\n";
    std::cout << " Resumen                   : " << summary.files_added << " importado(s), "
              << summary.clips_added << " agregado(s), "
              << summary.clips_moved << " reordenado(s), "
              << summary.other_clips_untouched << " externo(s) intacto(s)\n";
    std::cout << " Duracion total            : "
              << format_timecode_ms(summary.total_timeline_sec * 1000.0) << " ("
              << std::fixed << std::setprecision(3) << summary.total_timeline_sec << " s)\n\n";

    for (std::size_t i = 0; i < summary.changes.size(); ++i) {
        const auto& ch = summary.changes[i];
        std::cout << "  " << std::setw(3) << (i + 1) << ". [" << ch.action << "] "
                  << ch.filename << "  |  "
                  << format_timecode_ms(ch.position_sec * 1000.0) << " -> "
                  << format_timecode_ms((ch.position_sec + ch.end_sec) * 1000.0)
                  << "  (" << std::fixed << std::setprecision(2) << ch.end_sec << " s)\n";
    }
    ui::print_separator('=');
}

}

int run_ordenar_mode(const CliOptions& opts) {
    std::cout << " Modo             : Ordenar (alfanumerico en un mismo layer)\n";
    std::cout << " Carpeta ordenar  : " << openshot::path_to_utf8(fs::weakly_canonical(opts.ordenar_dir)) << "\n";
    std::cout << " Carpeta OpenShot : " << openshot::path_to_utf8(opts.openshot_dir) << "\n";
    ui::print_separator('-');

    if (!fs::exists(opts.ordenar_dir) || !fs::is_directory(opts.ordenar_dir)) {
        std::cerr << "\n[ERROR] No existe la carpeta 'ordenar': "
                  << openshot::path_to_utf8(opts.ordenar_dir) << "\n"
                  << "Crea esa carpeta y coloca ahi los archivos (ej. 1.png, 2.png, 3.png...).\n";
        return 1;
    }

    const auto files = collect_ordenar_files(opts.ordenar_dir);
    if (files.empty()) {
        std::cerr << "\n[ERROR] La carpeta '" << openshot::path_to_utf8(opts.ordenar_dir)
                  << "' esta vacia o no contiene archivos compatibles.\n";
        return 1;
    }

    std::vector<OrdenarMediaItem> items;
    items.reserve(files.size());
    for (const auto& f : files) {
        items.push_back(MediaProbe::probe_file(f));
    }

    std::cout << " Archivos a ordenar (" << items.size() << "):\n";
    for (std::size_t i = 0; i < items.size(); ++i) {
        std::cout << "   " << std::setw(3) << (i + 1) << ". " << items[i].filename << "\n";
    }
    ui::print_separator('-');

    OpenShotOrdenarOptions run_opts = opts.ordenar_opts;

    if (!opts.osp_file_explicit.empty()) {
        OpenShotOrdenar arranger;
        OpenShotOrdenarValidation val;
        if (!arranger.load_and_inspect(opts.osp_file_explicit, items, val)) {
            std::cerr << " [ERROR] " << val.error_message << "\n";
            return 3;
        }
        const auto summary = arranger.arrange_and_save(items, run_opts);
        print_ordenar_summary(summary);
        return summary.ok ? 0 : 3;
    }

    if (!fs::exists(opts.openshot_dir) || !fs::is_directory(opts.openshot_dir)) {
        std::cerr << " [ERROR] La carpeta de proyectos OpenShot no existe: "
                  << openshot::path_to_utf8(opts.openshot_dir) << "\n";
        return 1;
    }

    const auto projects = openshot::list_osp_projects(opts.openshot_dir);
    if (projects.empty()) {
        std::cerr << " [ERROR] No se encontraron archivos .osp en '"
                  << openshot::path_to_utf8(opts.openshot_dir) << "'.\n";
        return 1;
    }

    while (true) {
        const auto chosen = ui::prompt_select_osp_project(projects, "Elige proyecto .osp");
        if (!chosen.has_value()) {
            std::cout << " Saliendo sin modificar proyectos .osp.\n";
            return 0;
        }

        OpenShotOrdenar arranger;
        OpenShotOrdenarValidation val;
        if (!arranger.load_and_inspect(*chosen, items, val)) {
            std::cout << " [INVALIDO] " << val.error_message << "\n";
            continue;
        }

        std::cout << "\n";
        if (!opts.image_duration_explicit) {
            const auto dur = ui::prompt_positive_double("Cuantos segundos cada uno?",
                                                        run_opts.image_duration_sec);
            if (!dur.has_value()) {
                return 0;
            }
            run_opts.image_duration_sec = *dur;
        }

        if (!opts.target_track_explicit) {
            const auto track = ui::prompt_positive_int("En que layer? (ej. 1, 2, 3, 4, 5)",
                                                       val.suggested_track);
            if (!track.has_value()) {
                return 0;
            }
            run_opts.target_track = *track;
        }

        const auto summary = arranger.arrange_and_save(items, run_opts);
        print_ordenar_summary(summary);
        return summary.ok ? 0 : 3;
    }
}

}
