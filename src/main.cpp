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
 * Punto de entrada CLI: procesa argumentos, analiza los videos de inputsvideos/,
 * imprime el resumen, exporta sync_report.json/csv y ejecuta el flujo de OpenShot (.osp).
 */

#include "ffmpeg_audio_analyzer.hpp"
#include "openshot_project.hpp"
#include "report_writer.hpp"
#include "sync_calculator.hpp"
#include "time_format.hpp"
#include "types.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace {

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

struct CliOptions {
    fs::path input_root = "inputsvideos";
    fs::path output_dir = "FilesOutput";
    bool input_root_explicit = false;
    bool output_dir_explicit = false;
    std::string report_format = "both";
    vaa::DetectorConfig detector;

    fs::path openshot_dir = default_openshot_dir();
    fs::path osp_file_explicit;
    bool enable_openshot = true;
    vaa::OpenShotSyncOptions openshot_sync;

    bool show_help = false;
};

std::string to_lower_ascii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return s;
}

std::string trim_whitespace(std::string s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

std::string path_to_utf8(const fs::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

fs::path utf8_to_path(std::string_view utf8) {
    return fs::path(std::u8string(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

std::string current_iso_timestamp() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm tm_local{};
#ifdef _WIN32
    localtime_s(&tm_local, &tt);
#else
    localtime_r(&tt, &tm_local);
#endif
    char buf[32] = {0};
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm_local);
    return std::string(buf);
}

bool is_supported_media_file(const fs::path& p) {
    if (!fs::is_regular_file(p)) {
        return false;
    }
    const std::string name = path_to_utf8(p.filename());
    if (name.empty() || name[0] == '.') {
        return false;
    }
    static const std::set<std::string> kExts = {
        ".mp4", ".mov", ".mkv", ".avi", ".m4v", ".webm", ".mts", ".m2ts",
        ".mxf", ".mpg", ".mpeg", ".wmv", ".flv", ".ts",  ".3gp",
        ".wav", ".mp3", ".flac", ".aac", ".m4a", ".ogg", ".opus", ".aif", ".aiff", ".wma"
    };
    const std::string ext = to_lower_ascii(path_to_utf8(p.extension()));
    return kExts.count(ext) > 0;
}

std::vector<fs::path> collect_media_files(const fs::path& dir) {
    std::vector<fs::path> files;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (entry.is_regular_file(ec) && is_supported_media_file(entry.path())) {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end(), [](const fs::path& a, const fs::path& b) {
        return to_lower_ascii(path_to_utf8(a.filename())) <
               to_lower_ascii(path_to_utf8(b.filename()));
    });
    return files;
}

void print_help(const char* prog_name) {
    std::cout
        << "AVAOC (Alineador Video Audio y Otras Cosas) - Detector exacto de inicio de audio y OpenShot (.osp)\n\n"
        << "Uso:\n"
        << "  " << prog_name << " [opciones]\n\n"
        << "Carpetas por defecto:\n"
        << "  inputsvideos/primary/    Video de referencia principal\n"
        << "  inputsvideos/secondary/  Uno o mas videos secundarios a sincronizar\n"
        << "  FilesOutput/             Carpeta de salida (sync_report.json / sync_report.csv)\n"
        << "  " << path_to_utf8(default_openshot_dir()) << "  Carpeta de proyectos OpenShot (.osp)\n\n"
        << "Opciones de deteccion de audio:\n"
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
        << "Opciones de integracion con OpenShot (.osp):\n"
        << "  --openshot-dir <ruta>    Carpeta donde buscar proyectos .osp\n"
        << "  --osp-file <ruta>        Sincroniza directamente un archivo .osp (sin menu interactivo)\n"
        << "  --no-openshot            Omite el paso de modificacion de proyectos OpenShot (.osp)\n"
        << "  --snap-to-fps            Ajusta las posiciones al grid exacto de FPS del .osp (default: 0.001 s)\n"
        << "  --only-existing-clips    Solo mueve clips ya en el timeline (no agrega archivos sin clip)\n"
        << "  --no-backup              No genera copia de respaldo .osp.bak antes de guardar\n"
        << "  -h, --help               Muestra esta ayuda\n";
}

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

bool parse_cli(int argc, char* argv[], CliOptions& opts) {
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
        } else if (arg == "--input-dir") {
            const char* v = need_value(arg);
            if (!v) return false;
            opts.input_root = utf8_to_path(v);
            opts.input_root_explicit = true;
        } else if (arg == "--output-dir") {
            const char* v = need_value(arg);
            if (!v) return false;
            opts.output_dir = utf8_to_path(v);
            opts.output_dir_explicit = true;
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
        } else if (arg == "--threshold-linear") {
            const char* v = need_value(arg);
            if (!v) return false;
            double lin = 0.0;
            if (!parse_double_arg(arg, v, lin)) return false;
            if (lin <= 0.0 || lin > 1.0) {
                std::cerr << "[ERROR] --threshold-linear debe estar en el rango (0.0, 1.0].\n";
                return false;
            }
            opts.detector.threshold_dbfs = vaa::linear_to_db(lin);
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
        } else if (arg == "--no-dc-filter") {
            opts.detector.enable_dc_filter = false;
        } else if (arg == "--no-backtrack") {
            opts.detector.backtrack_to_sample = false;
        } else if (arg == "--full-scan") {
            opts.detector.full_scan = true;
        } else if (arg == "--verbose") {
            opts.detector.verbose = true;
        } else if (arg == "--format") {
            const char* v = need_value(arg);
            if (!v) return false;
            const std::string fmt = to_lower_ascii(v);
            if (fmt != "both" && fmt != "json" && fmt != "csv") {
                std::cerr << "[ERROR] --format debe ser 'both', 'json' o 'csv'.\n";
                return false;
            }
            opts.report_format = fmt;
        } else if (arg == "--openshot-dir") {
            const char* v = need_value(arg);
            if (!v) return false;
            opts.openshot_dir = utf8_to_path(v);
        } else if (arg == "--osp-file") {
            const char* v = need_value(arg);
            if (!v) return false;
            opts.osp_file_explicit = utf8_to_path(v);
        } else if (arg == "--no-openshot") {
            opts.enable_openshot = false;
        } else if (arg == "--snap-to-fps") {
            opts.openshot_sync.snap_to_fps = true;
        } else if (arg == "--only-existing-clips") {
            opts.openshot_sync.insert_unplaced_files = false;
        } else if (arg == "--no-backup") {
            opts.openshot_sync.create_backup = false;
        } else {
            std::cerr << "[ERROR] Argumento desconocido: " << arg << "\n"
                      << "Usa --help para ver las opciones disponibles.\n";
            return false;
        }
    }
    return true;
}

void resolve_default_paths(CliOptions& opts) {
    if (opts.input_root_explicit) {
        return;
    }
    if (fs::exists(opts.input_root)) {
        return;
    }
    fs::path probe = fs::current_path();
    for (int depth = 0; depth < 4; ++depth) {
        if (!probe.has_parent_path() || probe == probe.parent_path()) {
            break;
        }
        probe = probe.parent_path();
        if (fs::exists(probe / "inputsvideos")) {
            opts.input_root = probe / "inputsvideos";
            if (!opts.output_dir_explicit) {
                opts.output_dir = probe / "FilesOutput";
            }
            return;
        }
    }
}

void print_separator(char ch = '=', int width = 78) {
    std::cout << std::string(static_cast<std::size_t>(width), ch) << "\n";
}

void print_audio_diagnostics(const vaa::AudioStartResult& r) {
    std::cout << "  Audio info      : " << r.audio_codec << " | " << r.sample_rate << " Hz | "
              << r.channels << " ch";
    if (r.video_fps.has_value()) {
        std::cout << " | Video " << std::fixed << std::setprecision(2) << *r.video_fps << " fps";
    }
    if (r.duration_seconds > 0.0) {
        std::cout << " | Duracion " << vaa::format_timecode_ms(r.duration_seconds * 1000.0);
    }
    std::cout << "\n";
    std::cout << "  Piso de ruido   : RMS " << std::fixed << std::setprecision(1)
              << r.noise_floor_rms_dbfs << " dBFS (pico inicial " << r.noise_floor_peak_dbfs
              << " dBFS) | Post-inicio RMS: " << r.post_onset_rms_dbfs << " dBFS\n";
}

void print_validation_summary(const vaa::OpenShotValidationResult& val) {
    print_separator('-');
    std::cout << " Validacion del proyecto: " << path_to_utf8(val.osp_path.filename()) << "\n";
    print_separator('-');
    if (!val.file_loaded) {
        std::cout << " [INVALIDO] " << val.error_message << "\n";
        return;
    }

    std::cout << " FPS del proyecto : " << val.fps_num << "/" << val.fps_den << " ("
              << std::fixed << std::setprecision(2) << val.project_fps << " fps)\n";
    std::cout << " Contenido actual : " << val.total_files_in_osp << " archivo(s) en 'files', "
              << val.total_clips_in_osp << " clip(s) en 'clips'\n";
    std::cout << " Coincidencias    : Primary " << (val.primary_found ? "1/1" : "0/1")
              << " | Secondary " << val.matched_secondary_count << "/"
              << val.expected_secondary_count << "\n";

    if (!val.matched_assets.empty()) {
        std::cout << "\n Videos de inputsvideos/ detectados (se sincronizaran):\n";
        for (const auto& m : val.matched_assets) {
            std::cout << "   - [" << m.role << "] " << m.filename
                      << "  | clips en timeline: " << m.existing_clip_count
                      << (m.existing_clip_count == 0 ? " (se agregara al timeline)" : " (se movera)")
                      << "\n";
        }
    }

    if (!val.protected_assets.empty()) {
        std::cout << "\n Otros archivos/assets detectados (NO se moveran ni modificaran):\n";
        for (const auto& p : val.protected_assets) {
            std::cout << "   - [" << p.media_type << " en " << p.source << "] "
                      << p.osp_path_str << "\n";
        }
    }

    if (!val.missing_from_osp.empty()) {
        std::cout << "\n Videos de inputsvideos/ NO presentes en este .osp:\n";
        for (const auto& miss : val.missing_from_osp) {
            std::cout << "   - " << miss << "\n";
        }
    }

    for (const auto& w : val.warnings) {
        std::cout << " [AVISO] " << w << "\n";
    }

    if (val.is_valid) {
        std::cout << "\n [VALIDO] El proyecto cumple con las rutas de inputsvideos/ y metadatos OpenShot.\n";
    } else {
        std::cout << "\n [INVALIDO] " << val.error_message << "\n";
    }
}

void print_openshot_sync_summary(const vaa::OpenShotSyncSummary& summary, bool snap_to_fps) {
    print_separator('-');
    if (!summary.ok) {
        std::cerr << " [ERROR] No se pudo guardar el proyecto OpenShot: "
                  << summary.error_message << "\n";
        return;
    }

    std::cout << " [OK] Proyecto OpenShot actualizado: " << path_to_utf8(summary.osp_path) << "\n";
    if (!summary.backup_path.empty()) {
        std::cout << " [OK] Respaldo de seguridad creado : " << path_to_utf8(summary.backup_path)
                  << "\n";
    }
    std::cout << " Precision usada  : "
              << (snap_to_fps ? "Ajustada al grid de FPS del proyecto"
                              : "Milesima de segundo (0.001 s / 1 ms)")
              << "\n";
    std::cout << " Resumen          : " << summary.clips_moved << " clip(s) movido(s), "
              << summary.clips_added << " clip(s) agregado(s), "
              << summary.layers_added << " pista(s) creada(s), "
              << summary.protected_clips_untouched << " clip(s) externo(s) intacto(s)\n\n";

    for (const auto& ch : summary.changes) {
        std::cout << "  [" << ch.action << "] (" << ch.role << ") " << ch.filename
                  << "  | Track/Layer: " << ch.layer << "\n"
                  << "          position: " << std::fixed << std::setprecision(3)
                  << ch.old_position_sec << " s -> " << ch.new_position_sec << " s ("
                  << vaa::format_timecode_ms(ch.new_position_sec * 1000.0) << ")";
        if (ch.new_start_sec > 0.0 || ch.old_start_sec > 0.0) {
            std::cout << "  | start (recorte): " << ch.old_start_sec << " s -> "
                      << ch.new_start_sec << " s ("
                      << vaa::format_timecode_ms(ch.new_start_sec * 1000.0) << ")";
        }
        std::cout << "\n";
    }
    print_separator('=');
}

bool run_openshot_workflow(const vaa::SyncReport& report, const CliOptions& opts) {
    std::cout << "\n";
    print_separator('=');
    std::cout << " Integracion con OpenShot (.osp)\n";
    print_separator('=');

    if (!opts.osp_file_explicit.empty()) {
        vaa::OpenShotProject proj;
        vaa::OpenShotValidationResult val;
        proj.load_and_validate(opts.osp_file_explicit, report, val);
        print_validation_summary(val);
        if (!val.is_valid) {
            return false;
        }
        const auto summary = proj.apply_sync_and_save(report, opts.openshot_sync);
        print_openshot_sync_summary(summary, opts.openshot_sync.snap_to_fps);
        return summary.ok;
    }

    std::cout << " Carpeta de proyectos OpenShot: " << path_to_utf8(opts.openshot_dir) << "\n";
    if (!fs::exists(opts.openshot_dir) || !fs::is_directory(opts.openshot_dir)) {
        std::cout << " [AVISO] La carpeta de proyectos OpenShot no existe todavia.\n"
                  << "         Crea '" << path_to_utf8(opts.openshot_dir)
                  << "' y guarda ahi tus archivos .osp (o usa --openshot-dir).\n";
        print_separator('=');
        return true;
    }

    const auto projects = vaa::OpenShotProject::list_projects(opts.openshot_dir);
    if (projects.empty()) {
        std::cout << " [AVISO] No se encontraron archivos .osp en '"
                  << path_to_utf8(opts.openshot_dir) << "'.\n";
        print_separator('=');
        return true;
    }

    while (true) {
        std::cout << "\n Proyectos .osp encontrados:\n";
        for (std::size_t i = 0; i < projects.size(); ++i) {
            std::error_code ec;
            const auto bytes = fs::file_size(projects[i], ec);
            std::cout << "   [" << (i + 1) << "] " << path_to_utf8(projects[i].filename());
            if (!ec) {
                std::cout << "  (" << (bytes / 1024) << " KB)";
            }
            std::cout << "\n";
        }
        std::cout << "   [0] Salir sin modificar ningun proyecto\n\n";
        std::cout << " Elige el numero del proyecto .osp a validar y sincronizar: " << std::flush;

        std::string line;
        if (!std::getline(std::cin, line)) {
            std::cout << "\n [INFO] Entrada finalizada. No se modifico ningun proyecto .osp.\n";
            print_separator('=');
            return true;
        }
        line = trim_whitespace(line);
        if (line.empty()) {
            continue;
        }

        int choice = -1;
        try {
            std::size_t idx = 0;
            choice = std::stoi(line, &idx);
            if (idx != line.size()) {
                choice = -1;
            }
        } catch (...) {
            choice = -1;
        }

        if (choice == 0) {
            std::cout << " Saliendo sin modificar proyectos .osp.\n";
            print_separator('=');
            return true;
        }
        if (choice < 1 || static_cast<std::size_t>(choice) > projects.size()) {
            std::cout << " [AVISO] Opcion invalida. Ingresa un numero entre 0 y "
                      << projects.size() << ".\n";
            continue;
        }

        const fs::path& selected_osp = projects[static_cast<std::size_t>(choice - 1)];
        vaa::OpenShotProject proj;
        vaa::OpenShotValidationResult val;
        proj.load_and_validate(selected_osp, report, val);
        print_validation_summary(val);

        if (!val.is_valid) {
            std::cout << " Puedes elegir otro proyecto de la lista o ingresar 0 para salir.\n";
            continue;
        }

        std::cout << "\n ¿Deseas aplicar la sincronizacion y guardar '"
                  << path_to_utf8(selected_osp.filename()) << "'? [S/n]: " << std::flush;
        std::string confirm;
        if (!std::getline(std::cin, confirm)) {
            std::cout << "\n [INFO] Operacion cancelada.\n";
            print_separator('=');
            return true;
        }
        confirm = to_lower_ascii(trim_whitespace(confirm));
        if (!confirm.empty() && confirm != "s" && confirm != "si" && confirm != "y" &&
            confirm != "yes") {
            std::cout << " Operacion cancelada. Puedes elegir otro proyecto o 0 para salir.\n";
            continue;
        }

        const auto summary = proj.apply_sync_and_save(report, opts.openshot_sync);
        print_openshot_sync_summary(summary, opts.openshot_sync.snap_to_fps);
        return summary.ok;
    }
}

}

int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif

    CliOptions opts;
    if (!parse_cli(argc, argv, opts)) {
        return 1;
    }
    if (opts.show_help) {
        print_help(argv[0]);
        return 0;
    }

    resolve_default_paths(opts);

    const fs::path primary_dir = opts.input_root / "primary";
    const fs::path secondary_dir = opts.input_root / "secondary";

    print_separator('=');
    std::cout << " AVAOC (Alineador Video Audio y Otras Cosas)\n";
    std::cout << " Copyright (C) 2026 Diego Teren Lara Montero (Flamesdostuff) | GNU AGPLv3\n";
    print_separator('=');
    std::cout << " FFmpeg           : " << vaa::FFmpegAudioAnalyzer::ffmpeg_version_string() << "\n";
    std::cout << " Carpeta entrada  : " << path_to_utf8(fs::weakly_canonical(opts.input_root)) << "\n";
    std::cout << " Carpeta salida   : " << path_to_utf8(fs::weakly_canonical(opts.output_dir)) << "\n";
    std::cout << " Threshold        : " << std::fixed << std::setprecision(2)
              << opts.detector.threshold_dbfs << " dBFS (lineal "
              << std::setprecision(5) << vaa::db_to_linear(opts.detector.threshold_dbfs) << ")\n";
    std::cout << " Confirmacion     : " << std::setprecision(1) << opts.detector.confirm_ms
              << " ms | Ventana RMS: " << opts.detector.rms_window_ms
              << " ms | Hop: " << opts.detector.hop_ms << " ms\n";
    print_separator('-');

    if (!fs::exists(opts.input_root) || !fs::is_directory(opts.input_root)) {
        std::cerr << "\n[ERROR] No existe la carpeta base de entrada: "
                  << path_to_utf8(opts.input_root) << "\n"
                  << "Crea la estructura esperada y coloca tus videos:\n"
                  << "  " << path_to_utf8(primary_dir) << "    -> Video principal de referencia\n"
                  << "  " << path_to_utf8(secondary_dir) << "  -> Video(s) secundario(s) a sincronizar\n";
        return 1;
    }

    if (!fs::exists(primary_dir) || !fs::is_directory(primary_dir)) {
        std::cerr << "\n[ERROR] No existe la carpeta del video principal: "
                  << path_to_utf8(primary_dir) << "\n"
                  << "Crea esa carpeta y coloca ahi tu video de referencia.\n";
        return 1;
    }

    const auto primary_files = collect_media_files(primary_dir);
    if (primary_files.empty()) {
        std::cerr << "\n[ERROR] La carpeta '" << path_to_utf8(primary_dir)
                  << "' esta vacia o no contiene archivos de video/audio compatibles.\n"
                  << "Coloca el video principal (ej. .mp4, .mov, .mkv, .wav) dentro de esa carpeta.\n";
        return 1;
    }

    if (primary_files.size() > 1) {
        std::cout << "[AVISO] Se encontraron " << primary_files.size()
                  << " archivos en primary/. Se usara el primero en orden alfabetico:\n"
                  << "        -> " << path_to_utf8(primary_files.front().filename()) << "\n\n";
    }

    const bool secondary_dir_exists = fs::exists(secondary_dir) && fs::is_directory(secondary_dir);
    std::vector<fs::path> secondary_files;
    if (secondary_dir_exists) {
        secondary_files = collect_media_files(secondary_dir);
    }

    std::cout << "[PRIMARY] Analizando: " << path_to_utf8(primary_files.front().filename()) << " ...\n";
    vaa::SyncReport report;
    report.generated_at_iso = current_iso_timestamp();
    report.input_root = fs::weakly_canonical(opts.input_root);
    report.output_dir = fs::weakly_canonical(opts.output_dir);
    report.config = opts.detector;
    report.primary = vaa::FFmpegAudioAnalyzer::analyze_file(primary_files.front(), opts.detector);

    if (!report.primary.ok) {
        std::cerr << "  [ERROR] " << report.primary.error_message << "\n";
        return 1;
    }

    if (!report.primary.onset_detected) {
        std::cerr << "  [AVISO] No se detecto inicio de audio sobre el umbral ("
                  << opts.detector.threshold_dbfs << " dBFS).\n"
                  << "          Pico maximo analizado: " << std::fixed << std::setprecision(1)
                  << report.primary.analyzed_peak_dbfs << " dBFS.\n"
                  << "          Prueba reducir --threshold-db (ej. --threshold-db -45) o --confirm-ms.\n";
    } else {
        std::cout << "  Inicio de audio : " << vaa::format_timecode_ms(report.primary.onset_ms)
                  << "  |  " << vaa::format_seconds(report.primary.onset_seconds, 3)
                  << "  |  " << vaa::format_ms(report.primary.onset_ms, 3) << "\n";
        std::cout << "  Timeline ref.   : 00:00.000 (ancla principal)\n";
    }
    print_audio_diagnostics(report.primary);
    std::cout << "\n";

    if (!secondary_dir_exists) {
        std::cout << "[AVISO] No existe la carpeta de videos secundarios: "
                  << path_to_utf8(secondary_dir) << "\n"
                  << "        Crea esa carpeta y coloca ahi uno o mas clips para calcular offsets.\n\n";
    } else if (secondary_files.empty()) {
        std::cout << "[AVISO] La carpeta '" << path_to_utf8(secondary_dir)
                  << "' esta vacia (sin videos/audios compatibles).\n"
                  << "        Agrega uno o mas videos secundarios para calcular sus offsets de sincronizacion.\n\n";
    } else {
        std::cout << "[SECONDARY] Procesando " << secondary_files.size() << " archivo(s)...\n";
        print_separator('-');

        for (std::size_t i = 0; i < secondary_files.size(); ++i) {
            const auto& sec_path = secondary_files[i];
            std::cout << "(" << (i + 1) << "/" << secondary_files.size() << ") "
                      << path_to_utf8(sec_path.filename()) << "\n";

            const auto sec_audio = vaa::FFmpegAudioAnalyzer::analyze_file(sec_path, opts.detector);
            const auto sync_entry = vaa::compute_sync_entry(report.primary, sec_audio);
            report.secondaries.push_back(sync_entry);

            if (!sec_audio.ok) {
                std::cerr << "  [ERROR] " << sec_audio.error_message << "\n\n";
                continue;
            }
            if (!sec_audio.onset_detected) {
                std::cout << "  [AVISO] No se detecto inicio de audio sobre "
                          << opts.detector.threshold_dbfs << " dBFS (pico maximo: "
                          << std::fixed << std::setprecision(1) << sec_audio.analyzed_peak_dbfs
                          << " dBFS).\n";
                print_audio_diagnostics(sec_audio);
                std::cout << "\n";
                continue;
            }

            std::cout << "  Inicio de audio : " << vaa::format_timecode_ms(sec_audio.onset_ms)
                      << "  |  " << vaa::format_seconds(sec_audio.onset_seconds, 3)
                      << "  |  " << vaa::format_ms(sec_audio.onset_ms, 3) << "\n";

            if (report.primary.onset_detected) {
                std::cout << "  Offset timeline : "
                          << vaa::format_timecode_ms(sync_entry.timeline_offset_ms, true)
                          << "  |  " << vaa::format_seconds(sync_entry.timeline_offset_seconds, 3, true)
                          << "  |  " << vaa::format_ms(sync_entry.timeline_offset_ms, 3, true) << "\n";
                std::cout << "  Accion editor   : " << sync_entry.editor_instruction << "\n";
            }
            print_audio_diagnostics(sec_audio);
            std::cout << "\n";
        }
    }

    print_separator('-');
    std::cout << " Convencion de signo (Primary colocado en 00:00.000):\n"
              << "   Offset = T_primary - T_secondary\n"
              << "   (+) Positivo : El secundario tiene MENOS silencio inicial -> colocalo mas adelante (+Offset).\n"
              << "   (-) Negativo : El secundario tiene MAS silencio inicial   -> recorta |Offset| del inicio\n"
              << "                  (In-point = |Offset|) y colocalo en 00:00.000 (o muevelo a -|Offset|).\n";
    print_separator('-');

    bool export_ok = true;
    if (opts.report_format == "both" || opts.report_format == "json") {
        const fs::path json_path = opts.output_dir / "sync_report.json";
        std::string err;
        if (vaa::ReportWriter::write_json(report, json_path, err)) {
            std::cout << " [OK] Reporte JSON guardado en: " << path_to_utf8(json_path) << "\n";
        } else {
            std::cerr << " [ERROR] " << err << "\n";
            export_ok = false;
        }
    }
    if (opts.report_format == "both" || opts.report_format == "csv") {
        const fs::path csv_path = opts.output_dir / "sync_report.csv";
        std::string err;
        if (vaa::ReportWriter::write_csv(report, csv_path, err)) {
            std::cout << " [OK] Reporte CSV  guardado en: " << path_to_utf8(csv_path) << "\n";
        } else {
            std::cerr << " [ERROR] " << err << "\n";
            export_ok = false;
        }
    }
    print_separator('=');

    if (!export_ok || !report.primary.onset_detected) {
        return 2;
    }

    if (opts.enable_openshot) {
        if (!run_openshot_workflow(report, opts)) {
            return 3;
        }
    }

    return 0;
}
