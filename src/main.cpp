#include "ffmpeg_audio_analyzer.hpp"
#include "report_writer.hpp"
#include "sync_calculator.hpp"
#include "time_format.hpp"
#include "types.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace {

struct CliOptions {
    fs::path input_root = "inputsvideos";
    fs::path output_dir = "FilesOutput";
    bool input_root_explicit = false;
    bool output_dir_explicit = false;
    std::string report_format = "both"; // "both", "json", "csv"
    vaa::DetectorConfig detector;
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
        << "VideoAudioAligner - Detector exacto de inicio de audio y sincronizacion de timeline\n\n"
        << "Uso:\n"
        << "  " << prog_name << " [opciones]\n\n"
        << "Carpetas por defecto:\n"
        << "  inputsvideos/primary/    Video de referencia principal\n"
        << "  inputsvideos/secondary/  Uno o mas videos secundarios a sincronizar\n"
        << "  FilesOutput/             Carpeta de salida (sync_report.json / sync_report.csv)\n\n"
        << "Opciones:\n"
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
        << "  --verbose                Muestra advertencias internas de FFmpeg\n"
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
        } else {
            std::cerr << "[ERROR] Argumento desconocido: " << arg << "\n"
                      << "Usa --help para ver las opciones disponibles.\n";
            return false;
        }
    }
    return true;
}

// If launched from build/Release or out/build/... without explicit paths, walk up a few
// directories to find the repo root containing "inputsvideos".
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

} // namespace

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
    std::cout << " VideoAudioAligner - Sincronizacion Exacta de Inicio de Audio\n";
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

    // Validate folder structure clearly.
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

    // 1. Analyze Primary Video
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

    // 2. Analyze Secondary Videos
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

    // 3. Summary Legend
    print_separator('-');
    std::cout << " Convencion de signo (Primary colocado en 00:00.000):\n"
              << "   Offset = T_primary - T_secondary\n"
              << "   (+) Positivo : El secundario tiene MENOS silencio inicial -> colocalo mas adelante (+Offset).\n"
              << "   (-) Negativo : El secundario tiene MAS silencio inicial   -> recorta |Offset| del inicio\n"
              << "                  (In-point = |Offset|) y colocalo en 00:00.000 (o muevelo a -|Offset|).\n";
    print_separator('-');

    // 4. Export reports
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
    return 0;
}
