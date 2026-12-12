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
 * Implementacion del parseo de argumentos CLI, validacion de flags y resolucion de carpetas base.
 */

#include "cli_options.hpp"
#include "openshot_common.hpp"
#include "time_format.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace fs = std::filesystem;

namespace vaa {

namespace {

bool parse_double_arg(const std::string& flag, const std::string& val, double& out) {
    try {
        std::size_t idx = 0;
        out = std::stod(val, &idx);
        if (idx != val.size() || !std::isfinite(out)) {
            std::cerr << "[ERROR] Valor numerico invalido para " << flag << ": " << val << "\n";
            return false;
        }
        return true;
    } catch (...) {
        std::cerr << "[ERROR] Valor numerico invalido para " << flag << ": " << val << "\n";
        return false;
    }
}

bool parse_int64_arg(const std::string& flag, const std::string& val, std::int64_t& out) {
    try {
        std::size_t idx = 0;
        out = std::stoll(val, &idx);
        if (idx != val.size()) {
            std::cerr << "[ERROR] Valor entero invalido para " << flag << ": " << val << "\n";
            return false;
        }
        return true;
    } catch (...) {
        std::cerr << "[ERROR] Valor entero invalido para " << flag << ": " << val << "\n";
        return false;
    }
}

}

fs::path default_openshot_dir() {
#ifdef _WIN32
    return fs::path(R"(C:\Users\YEYIAN\OpenshotP)");
#else
    if (const char* home = std::getenv("HOME"); home && *home) {
        return fs::path(home) / "OpenshotP";
    }
    return fs::path("OpenshotP");
#endif
}

void print_help(const char* prog_name) {
    std::cout
        << "AVAOC (Alineador Video Audio y Otras Cosas) - Detector exacto de inicio de audio y OpenShot (.osp)\n\n"
        << "Uso:\n"
        << "  " << prog_name << " [opciones]\n\n"
        << "Modos:\n"
        << "  --mode <align|ordenar>   Elige modo directamente (sin flag muestra menu inicial)\n\n"
        << "Carpetas por defecto:\n"
        << "  inputsvideos/primary/    Video de referencia principal (modo align)\n"
        << "  inputsvideos/secondary/  Videos secundarios a sincronizar (modo align)\n"
        << "  ordenar/                 Archivos a colocar en orden alfanumerico (modo ordenar)\n"
        << "  FilesOutput/             Carpeta de salida (sync_report.json / sync_report.csv)\n"
        << "  " << openshot::path_to_utf8(default_openshot_dir()) << "  Carpeta de proyectos OpenShot (.osp)\n\n"
        << "Opciones de modo Alinear:\n"
        << "  --input-dir <ruta>       Carpeta base de entrada (default: inputsvideos)\n"
        << "  --output-dir <ruta>      Carpeta de salida para reportes (default: FilesOutput)\n"
        << "  --threshold-db <dBFS>    Umbral de inicio de audio en dBFS (default: -35.0)\n"
        << "  --threshold-linear <v>   Umbral en amplitud lineal (0.0 .. 1.0], alternativa a dBFS\n"
        << "  --confirm-ms <ms>        Ventana minima continua sobre el umbral en ms (default: 40.0)\n"
        << "  --window-ms <ms>         Ventana RMS de analisis en ms (default: 10.0)\n"
        << "  --hop-ms <ms>            Paso de evaluacion RMS en ms (default: 1.0)\n"
        << "  --no-dc-filter           Desactiva el filtro pasa-altos DC (~10 Hz)\n"
        << "  --no-backtrack           Desactiva el refinamiento exacto al sample de ataque\n"
        << "  --full-scan              Decodifica el archivo completo (sin parada temprana)\n"
        << "  --format <both|json|csv> Formato de reporte a exportar (default: both)\n"
        << "  --verbose                Muestra advertencias internas de FFmpeg\n\n"
        << "Opciones de modo Ordenar:\n"
        << "  --ordenar-dir <ruta>     Carpeta con los archivos a ordenar (default: ordenar)\n"
        << "  --image-duration <seg>   Segundos por cada archivo de imagen (default: 10.0)\n"
        << "  --layer <numero>         Numero de layer en OpenShot (ej. 1, 2, 3, 4, 5)\n\n"
        << "Opciones de OpenShot (.osp):\n"
        << "  --openshot-dir <ruta>    Carpeta donde buscar proyectos .osp\n"
        << "  --osp-file <ruta>        Modifica directamente un archivo .osp (sin menu de seleccion)\n"
        << "  --no-openshot            Omite el paso de modificacion de proyectos OpenShot (.osp)\n"
        << "  --snap-to-fps            Ajusta las posiciones al grid exacto de FPS del .osp\n"
        << "  --only-existing-clips    Solo mueve clips ya en el timeline (modo align)\n"
        << "  --no-backup              No genera copia de respaldo .osp.bak antes de guardar\n"
        << "  -h, --help               Muestra esta ayuda\n";
}

bool parse_cli(int argc, char* argv[], CliOptions& opts) {
    opts.openshot_dir = default_openshot_dir();
    bool saw_align_specific = false;
    bool saw_ordenar_specific = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto need_value = [&](const std::string& flag) -> const char* {
            if (i + 1 >= argc) {
                std::cerr << "[ERROR] Falta el valor para " << flag << "\n";
                return nullptr;
            }
            return argv[++i];
        };

        if (arg == "-h" || arg == "--help") {
            opts.show_help = true;
            return true;
        } else if (arg == "--mode") {
            const char* v = need_value(arg);
            if (!v) return false;
            const std::string m = openshot::to_lower_ascii(v);
            if (m != "align" && m != "alinear" && m != "ordenar" && m != "order" && m != "sort") {
                std::cerr << "[ERROR] --mode debe ser 'align' o 'ordenar'.\n";
                return false;
            }
            opts.mode = (m == "align" || m == "alinear") ? "align" : "ordenar";
        } else if (arg == "--input-dir") {
            const char* v = need_value(arg);
            if (!v) return false;
            opts.input_root = openshot::utf8_to_path(v);
            opts.input_root_explicit = true;
            saw_align_specific = true;
        } else if (arg == "--output-dir") {
            const char* v = need_value(arg);
            if (!v) return false;
            opts.output_dir = openshot::utf8_to_path(v);
            opts.output_dir_explicit = true;
            saw_align_specific = true;
        } else if (arg == "--ordenar-dir") {
            const char* v = need_value(arg);
            if (!v) return false;
            opts.ordenar_dir = openshot::utf8_to_path(v);
            opts.ordenar_dir_explicit = true;
            saw_ordenar_specific = true;
        } else if (arg == "--image-duration") {
            const char* v = need_value(arg);
            if (!v) return false;
            double sec = 0.0;
            if (!parse_double_arg(arg, v, sec)) return false;
            if (sec <= 0.0) {
                std::cerr << "[ERROR] --image-duration debe ser mayor a 0 segundos.\n";
                return false;
            }
            opts.ordenar_opts.image_duration_sec = sec;
            opts.image_duration_explicit = true;
            saw_ordenar_specific = true;
        } else if (arg == "--layer") {
            const char* v = need_value(arg);
            if (!v) return false;
            std::int64_t layer = 0;
            if (!parse_int64_arg(arg, v, layer)) return false;
            if (layer <= 0) {
                std::cerr << "[ERROR] --layer debe ser un entero positivo (ej. 1, 2, 3, 4, 5).\n";
                return false;
            }
            opts.ordenar_opts.target_track = layer;
            opts.target_track_explicit = true;
            saw_ordenar_specific = true;
        } else if (arg == "--threshold-db") {
            const char* v = need_value(arg);
            if (!v) return false;
            double db = 0.0;
            if (!parse_double_arg(arg, v, db)) return false;
            if (db > 0.0 || db < -120.0) {
                std::cerr << "[ERROR] --threshold-db debe estar entre -120.0 y 0.0 dBFS.\n";
                return false;
            }
            opts.detector.threshold_dbfs = db;
            saw_align_specific = true;
        } else if (arg == "--threshold-linear") {
            const char* v = need_value(arg);
            if (!v) return false;
            double lin = 0.0;
            if (!parse_double_arg(arg, v, lin)) return false;
            if (lin <= 0.0 || lin > 1.0) {
                std::cerr << "[ERROR] --threshold-linear debe estar en el rango (0.0, 1.0].\n";
                return false;
            }
            opts.detector.threshold_dbfs = linear_to_db(lin);
            saw_align_specific = true;
        } else if (arg == "--confirm-ms") {
            const char* v = need_value(arg);
            if (!v) return false;
            double ms = 0.0;
            if (!parse_double_arg(arg, v, ms)) return false;
            if (ms < 0.0) {
                std::cerr << "[ERROR] --confirm-ms no puede ser negativo.\n";
                return false;
            }
            opts.detector.confirm_ms = ms;
            saw_align_specific = true;
        } else if (arg == "--window-ms") {
            const char* v = need_value(arg);
            if (!v) return false;
            double ms = 0.0;
            if (!parse_double_arg(arg, v, ms)) return false;
            if (ms <= 0.0) {
                std::cerr << "[ERROR] --window-ms debe ser mayor a 0.\n";
                return false;
            }
            opts.detector.rms_window_ms = ms;
            saw_align_specific = true;
        } else if (arg == "--hop-ms") {
            const char* v = need_value(arg);
            if (!v) return false;
            double ms = 0.0;
            if (!parse_double_arg(arg, v, ms)) return false;
            if (ms <= 0.0) {
                std::cerr << "[ERROR] --hop-ms debe ser mayor a 0.\n";
                return false;
            }
            opts.detector.hop_ms = ms;
            saw_align_specific = true;
        } else if (arg == "--no-dc-filter") {
            opts.detector.enable_dc_filter = false;
            saw_align_specific = true;
        } else if (arg == "--no-backtrack") {
            opts.detector.backtrack_to_sample = false;
            saw_align_specific = true;
        } else if (arg == "--full-scan") {
            opts.detector.full_scan = true;
            saw_align_specific = true;
        } else if (arg == "--verbose") {
            opts.detector.verbose = true;
        } else if (arg == "--format") {
            const char* v = need_value(arg);
            if (!v) return false;
            const std::string fmt = openshot::to_lower_ascii(v);
            if (fmt != "both" && fmt != "json" && fmt != "csv") {
                std::cerr << "[ERROR] --format debe ser 'both', 'json' o 'csv'.\n";
                return false;
            }
            opts.report_format = fmt;
            saw_align_specific = true;
        } else if (arg == "--openshot-dir") {
            const char* v = need_value(arg);
            if (!v) return false;
            opts.openshot_dir = openshot::utf8_to_path(v);
        } else if (arg == "--osp-file") {
            const char* v = need_value(arg);
            if (!v) return false;
            opts.osp_file_explicit = openshot::utf8_to_path(v);
        } else if (arg == "--no-openshot") {
            opts.enable_openshot = false;
            saw_align_specific = true;
        } else if (arg == "--snap-to-fps") {
            opts.openshot_sync.snap_to_fps = true;
            opts.ordenar_opts.snap_to_fps = true;
        } else if (arg == "--only-existing-clips") {
            opts.openshot_sync.insert_unplaced_files = false;
            saw_align_specific = true;
        } else if (arg == "--no-backup") {
            opts.openshot_sync.create_backup = false;
            opts.ordenar_opts.create_backup = false;
        } else {
            std::cerr << "[ERROR] Argumento desconocido: " << arg << "\n"
                      << "Usa --help para ver las opciones disponibles.\n";
            return false;
        }
    }

    if (opts.mode.empty()) {
        if (saw_ordenar_specific && !saw_align_specific) {
            opts.mode = "ordenar";
        } else if (saw_align_specific && !saw_ordenar_specific) {
            opts.mode = "align";
        }
    }
    return true;
}

void resolve_default_paths(CliOptions& opts) {
    fs::path repo_root;
    if (fs::exists("inputsvideos") || fs::exists("ordenar")) {
        repo_root = fs::current_path();
    } else {
        fs::path probe = fs::current_path();
        for (int depth = 0; depth < 4; ++depth) {
            if (!probe.has_parent_path() || probe == probe.parent_path()) {
                break;
            }
            probe = probe.parent_path();
            if (fs::exists(probe / "inputsvideos") || fs::exists(probe / "ordenar")) {
                repo_root = probe;
                break;
            }
        }
    }

    if (repo_root.empty()) {
        return;
    }

    if (!opts.input_root_explicit && !fs::exists(opts.input_root)) {
        opts.input_root = repo_root / "inputsvideos";
    }
    if (!opts.output_dir_explicit && !fs::exists(opts.output_dir)) {
        opts.output_dir = repo_root / "FilesOutput";
    }
    if (!opts.ordenar_dir_explicit && !fs::exists(opts.ordenar_dir)) {
        opts.ordenar_dir = repo_root / "ordenar";
    }
}

}
