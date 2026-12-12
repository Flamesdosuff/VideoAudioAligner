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
 * Implementacion del flujo del modo Alinear: detecta el inicio del audio en primary y secondary,
 * exporta sync_report.json/csv y ofrece sincronizar proyectos OpenShot (.osp).
 */

#include "mode_align.hpp"
#include "console_ui.hpp"
#include "ffmpeg_audio_analyzer.hpp"
#include "openshot_common.hpp"
#include "openshot_sync.hpp"
#include "report_writer.hpp"
#include "sync_calculator.hpp"
#include "time_format.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <set>
#include <vector>

namespace fs = std::filesystem;

namespace vaa {

namespace {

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
    const std::string name = openshot::path_to_utf8(p.filename());
    if (name.empty() || name[0] == '.') {
        return false;
    }
    static const std::set<std::string> kExts = {
        ".mp4", ".mov", ".mkv", ".avi", ".m4v", ".webm", ".mts", ".m2ts",
        ".mxf", ".mpg", ".mpeg", ".wmv", ".flv", ".ts",  ".3gp",
        ".wav", ".mp3", ".flac", ".aac", ".m4a", ".ogg", ".opus", ".aif", ".aiff", ".wma"
    };
    const std::string ext = openshot::to_lower_ascii(openshot::path_to_utf8(p.extension()));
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
        return openshot::natural_alphanumeric_less(openshot::path_to_utf8(a.filename()),
                                                   openshot::path_to_utf8(b.filename()));
    });
    return files;
}

void print_audio_diagnostics(const AudioStartResult& r) {
    std::cout << "  Audio info      : " << r.audio_codec << " | " << r.sample_rate << " Hz | "
              << r.channels << " ch";
    if (r.video_fps.has_value()) {
        std::cout << " | Video " << std::fixed << std::setprecision(2) << *r.video_fps << " fps";
    }
    if (r.duration_seconds > 0.0) {
        std::cout << " | Duracion " << format_timecode_ms(r.duration_seconds * 1000.0);
    }
    std::cout << "\n";
    std::cout << "  Piso de ruido   : RMS " << std::fixed << std::setprecision(1)
              << r.noise_floor_rms_dbfs << " dBFS (pico inicial " << r.noise_floor_peak_dbfs
              << " dBFS) | Post-inicio RMS: " << r.post_onset_rms_dbfs << " dBFS\n";
}

void print_validation_summary(const OpenShotValidationResult& val) {
    ui::print_separator('-');
    std::cout << " Validacion del proyecto: " << openshot::path_to_utf8(val.osp_path.filename()) << "\n";
    ui::print_separator('-');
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

void print_openshot_sync_summary(const OpenShotSyncSummary& summary, bool snap_to_fps) {
    ui::print_separator('-');
    if (!summary.ok) {
        std::cerr << " [ERROR] No se pudo guardar el proyecto OpenShot: "
                  << summary.error_message << "\n";
        return;
    }

    std::cout << " [OK] Proyecto OpenShot actualizado: " << openshot::path_to_utf8(summary.osp_path) << "\n";
    if (!summary.backup_path.empty()) {
        std::cout << " [OK] Respaldo de seguridad creado : "
                  << openshot::path_to_utf8(summary.backup_path) << "\n";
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
                  << "  | Layer: " << openshot::layer_to_track_number(ch.layer) << "\n"
                  << "          position: " << std::fixed << std::setprecision(3)
                  << ch.old_position_sec << " s -> " << ch.new_position_sec << " s ("
                  << format_timecode_ms(ch.new_position_sec * 1000.0) << ")";
        if (ch.new_start_sec > 0.0 || ch.old_start_sec > 0.0) {
            std::cout << "  | start (recorte): " << ch.old_start_sec << " s -> "
                      << ch.new_start_sec << " s ("
                      << format_timecode_ms(ch.new_start_sec * 1000.0) << ")";
        }
        std::cout << "\n";
    }
    ui::print_separator('=');
}

bool run_openshot_sync_step(const SyncReport& report, const CliOptions& opts) {
    std::cout << "\n";
    ui::print_separator('=');
    std::cout << " Integracion con OpenShot (.osp)\n";
    ui::print_separator('=');

    if (!opts.osp_file_explicit.empty()) {
        OpenShotSync syncer;
        OpenShotValidationResult val;
        syncer.load_and_validate(opts.osp_file_explicit, report, val);
        print_validation_summary(val);
        if (!val.is_valid) {
            return false;
        }
        const auto summary = syncer.apply_and_save(report, opts.openshot_sync);
        print_openshot_sync_summary(summary, opts.openshot_sync.snap_to_fps);
        return summary.ok;
    }

    std::cout << " Carpeta de proyectos OpenShot: " << openshot::path_to_utf8(opts.openshot_dir) << "\n";
    if (!fs::exists(opts.openshot_dir) || !fs::is_directory(opts.openshot_dir)) {
        std::cout << " [AVISO] La carpeta de proyectos OpenShot no existe todavia.\n"
                  << "         Crea '" << openshot::path_to_utf8(opts.openshot_dir)
                  << "' y guarda ahi tus archivos .osp (o usa --openshot-dir).\n";
        ui::print_separator('=');
        return true;
    }

    const auto projects = openshot::list_osp_projects(opts.openshot_dir);
    if (projects.empty()) {
        std::cout << " [AVISO] No se encontraron archivos .osp en '"
                  << openshot::path_to_utf8(opts.openshot_dir) << "'.\n";
        ui::print_separator('=');
        return true;
    }

    while (true) {
        const auto chosen = ui::prompt_select_osp_project(
            projects, "Elige el numero del proyecto .osp a validar y sincronizar");
        if (!chosen.has_value()) {
            std::cout << " Saliendo sin modificar proyectos .osp.\n";
            ui::print_separator('=');
            return true;
        }

        OpenShotSync syncer;
        OpenShotValidationResult val;
        syncer.load_and_validate(*chosen, report, val);
        print_validation_summary(val);

        if (!val.is_valid) {
            std::cout << " Puedes elegir otro proyecto de la lista o ingresar 0 para salir.\n";
            continue;
        }

        if (!ui::prompt_yes_no("Aplicar sincronizacion y guardar '" +
                               openshot::path_to_utf8(chosen->filename()) + "'?",
                               true)) {
            std::cout << " Operacion cancelada. Puedes elegir otro proyecto o 0 para salir.\n";
            continue;
        }

        const auto summary = syncer.apply_and_save(report, opts.openshot_sync);
        print_openshot_sync_summary(summary, opts.openshot_sync.snap_to_fps);
        return summary.ok;
    }
}

}

int run_align_mode(const CliOptions& opts) {
    const fs::path primary_dir = opts.input_root / "primary";
    const fs::path secondary_dir = opts.input_root / "secondary";

    std::cout << " Modo             : Alinear audio y video\n";
    std::cout << " FFmpeg           : " << FFmpegAudioAnalyzer::ffmpeg_version_string() << "\n";
    std::cout << " Carpeta entrada  : " << openshot::path_to_utf8(fs::weakly_canonical(opts.input_root)) << "\n";
    std::cout << " Carpeta salida   : " << openshot::path_to_utf8(fs::weakly_canonical(opts.output_dir)) << "\n";
    std::cout << " Threshold        : " << std::fixed << std::setprecision(2)
              << opts.detector.threshold_dbfs << " dBFS (lineal "
              << std::setprecision(5) << db_to_linear(opts.detector.threshold_dbfs) << ")\n";
    std::cout << " Confirmacion     : " << std::setprecision(1) << opts.detector.confirm_ms
              << " ms | Ventana RMS: " << opts.detector.rms_window_ms
              << " ms | Hop: " << opts.detector.hop_ms << " ms\n";
    ui::print_separator('-');

    if (!fs::exists(opts.input_root) || !fs::is_directory(opts.input_root)) {
        std::cerr << "\n[ERROR] No existe la carpeta base de entrada: "
                  << openshot::path_to_utf8(opts.input_root) << "\n"
                  << "Crea la estructura esperada y coloca tus videos:\n"
                  << "  " << openshot::path_to_utf8(primary_dir) << "    -> Video principal\n"
                  << "  " << openshot::path_to_utf8(secondary_dir) << "  -> Videos secundarios\n";
        return 1;
    }

    if (!fs::exists(primary_dir) || !fs::is_directory(primary_dir)) {
        std::cerr << "\n[ERROR] No existe la carpeta del video principal: "
                  << openshot::path_to_utf8(primary_dir) << "\n";
        return 1;
    }

    const auto primary_files = collect_media_files(primary_dir);
    if (primary_files.empty()) {
        std::cerr << "\n[ERROR] La carpeta '" << openshot::path_to_utf8(primary_dir)
                  << "' esta vacia o no contiene archivos de video/audio compatibles.\n";
        return 1;
    }

    if (primary_files.size() > 1) {
        std::cout << "[AVISO] Se encontraron " << primary_files.size()
                  << " archivos en primary/. Se usara: "
                  << openshot::path_to_utf8(primary_files.front().filename()) << "\n\n";
    }

    const bool secondary_dir_exists = fs::exists(secondary_dir) && fs::is_directory(secondary_dir);
    std::vector<fs::path> secondary_files;
    if (secondary_dir_exists) {
        secondary_files = collect_media_files(secondary_dir);
    }

    std::cout << "[PRIMARY] Analizando: " << openshot::path_to_utf8(primary_files.front().filename()) << " ...\n";
    SyncReport report;
    report.generated_at_iso = current_iso_timestamp();
    report.input_root = fs::weakly_canonical(opts.input_root);
    report.output_dir = fs::weakly_canonical(opts.output_dir);
    report.config = opts.detector;
    report.primary = FFmpegAudioAnalyzer::analyze_file(primary_files.front(), opts.detector);

    if (!report.primary.ok) {
        std::cerr << "  [ERROR] " << report.primary.error_message << "\n";
        return 1;
    }

    if (!report.primary.onset_detected) {
        std::cerr << "  [AVISO] No se detecto inicio de audio sobre el umbral ("
                  << opts.detector.threshold_dbfs << " dBFS). Pico maximo: "
                  << std::fixed << std::setprecision(1) << report.primary.analyzed_peak_dbfs << " dBFS.\n";
    } else {
        std::cout << "  Inicio de audio : " << format_timecode_ms(report.primary.onset_ms)
                  << "  |  " << format_seconds(report.primary.onset_seconds, 3)
                  << "  |  " << format_ms(report.primary.onset_ms, 3) << "\n";
        std::cout << "  Timeline ref.   : 00:00.000 (ancla principal)\n";
    }
    print_audio_diagnostics(report.primary);
    std::cout << "\n";

    if (!secondary_dir_exists) {
        std::cout << "[AVISO] No existe la carpeta de videos secundarios: "
                  << openshot::path_to_utf8(secondary_dir) << "\n\n";
    } else if (secondary_files.empty()) {
        std::cout << "[AVISO] La carpeta '" << openshot::path_to_utf8(secondary_dir)
                  << "' esta vacia (sin videos/audios compatibles).\n\n";
    } else {
        std::cout << "[SECONDARY] Procesando " << secondary_files.size() << " archivo(s)...\n";
        ui::print_separator('-');

        for (std::size_t i = 0; i < secondary_files.size(); ++i) {
            const auto& sec_path = secondary_files[i];
            std::cout << "(" << (i + 1) << "/" << secondary_files.size() << ") "
                      << openshot::path_to_utf8(sec_path.filename()) << "\n";

            const auto sec_audio = FFmpegAudioAnalyzer::analyze_file(sec_path, opts.detector);
            const auto sync_entry = compute_sync_entry(report.primary, sec_audio);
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

            std::cout << "  Inicio de audio : " << format_timecode_ms(sec_audio.onset_ms)
                      << "  |  " << format_seconds(sec_audio.onset_seconds, 3)
                      << "  |  " << format_ms(sec_audio.onset_ms, 3) << "\n";

            if (report.primary.onset_detected) {
                std::cout << "  Offset timeline : "
                          << format_timecode_ms(sync_entry.timeline_offset_ms, true)
                          << "  |  " << format_seconds(sync_entry.timeline_offset_seconds, 3, true)
                          << "  |  " << format_ms(sync_entry.timeline_offset_ms, 3, true) << "\n";
                std::cout << "  Accion editor   : " << sync_entry.editor_instruction << "\n";
            }
            print_audio_diagnostics(sec_audio);
            std::cout << "\n";
        }
    }

    ui::print_separator('-');
    std::cout << " Convencion de signo (Primary colocado en 00:00.000):\n"
              << "   Offset = T_primary - T_secondary\n"
              << "   (+) Positivo : El secundario tiene MENOS silencio inicial -> colocalo mas adelante (+Offset).\n"
              << "   (-) Negativo : El secundario tiene MAS silencio inicial   -> recorta |Offset| del inicio\n"
              << "                  (In-point = |Offset|) y colocalo en 00:00.000 (o muevelo a -|Offset|).\n";
    ui::print_separator('-');

    bool export_ok = true;
    if (opts.report_format == "both" || opts.report_format == "json") {
        const fs::path json_path = opts.output_dir / "sync_report.json";
        std::string err;
        if (ReportWriter::write_json(report, json_path, err)) {
            std::cout << " [OK] Reporte JSON guardado en: " << openshot::path_to_utf8(json_path) << "\n";
        } else {
            std::cerr << " [ERROR] " << err << "\n";
            export_ok = false;
        }
    }
    if (opts.report_format == "both" || opts.report_format == "csv") {
        const fs::path csv_path = opts.output_dir / "sync_report.csv";
        std::string err;
        if (ReportWriter::write_csv(report, csv_path, err)) {
            std::cout << " [OK] Reporte CSV  guardado en: " << openshot::path_to_utf8(csv_path) << "\n";
        } else {
            std::cerr << " [ERROR] " << err << "\n";
            export_ok = false;
        }
    }
    ui::print_separator('=');

    if (!export_ok || !report.primary.onset_detected) {
        return 2;
    }

    if (opts.enable_openshot) {
        if (!run_openshot_sync_step(report, opts)) {
            return 3;
        }
    }

    return 0;
}

}
