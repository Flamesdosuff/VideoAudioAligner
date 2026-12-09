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
 * Implementacion del exportador de reportes que guarda los tiempos de inicio de audio,
 * offsets y diagnosticos en sync_report.json y sync_report.csv.
 */

#include "report_writer.hpp"
#include "time_format.hpp"

#include <cstdio>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

namespace vaa {

namespace {

std::string path_to_utf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string json_escape(const std::string& input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (unsigned char c : input) {
        switch (c) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

std::string csv_escape(const std::string& input) {
    bool needs_quotes = false;
    for (char c : input) {
        if (c == ',' || c == '"' || c == '\n' || c == '\r') {
            needs_quotes = true;
            break;
        }
    }
    if (!needs_quotes) {
        return input;
    }
    std::string out = "\"";
    for (char c : input) {
        if (c == '"') {
            out += "\"\"";
        } else {
            out.push_back(c);
        }
    }
    out.push_back('"');
    return out;
}

std::string fmt_num(double val, int precision = 3) {
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << std::fixed << std::setprecision(precision) << val;
    return oss.str();
}

void write_audio_fields_json(std::ostream& out,
                             const AudioStartResult& r,
                             const std::string& indent) {
    out << indent << "\"filename\": \"" << json_escape(r.filename) << "\",\n";
    out << indent << "\"path\": \"" << json_escape(path_to_utf8(r.file_path)) << "\",\n";
    out << indent << "\"ok\": " << (r.ok ? "true" : "false") << ",\n";
    out << indent << "\"error\": "
        << (r.error_message.empty() ? "null" : ("\"" + json_escape(r.error_message) + "\""))
        << ",\n";
    out << indent << "\"onset_detected\": " << (r.onset_detected ? "true" : "false") << ",\n";
    if (r.onset_detected) {
        out << indent << "\"audio_start_ms\": " << fmt_num(r.onset_ms, 3) << ",\n";
        out << indent << "\"audio_start_seconds\": " << fmt_num(r.onset_seconds, 6) << ",\n";
        out << indent << "\"audio_start_timecode\": \""
            << json_escape(format_timecode_ms(r.onset_ms)) << "\",\n";
    } else {
        out << indent << "\"audio_start_ms\": null,\n";
        out << indent << "\"audio_start_seconds\": null,\n";
        out << indent << "\"audio_start_timecode\": null,\n";
    }
    out << indent << "\"sample_rate_hz\": " << r.sample_rate << ",\n";
    out << indent << "\"channels\": " << r.channels << ",\n";
    out << indent << "\"audio_codec\": \"" << json_escape(r.audio_codec) << "\",\n";
    out << indent << "\"duration_seconds\": " << fmt_num(r.duration_seconds, 3) << ",\n";
    if (r.video_fps.has_value()) {
        out << indent << "\"video_fps\": " << fmt_num(*r.video_fps, 3) << ",\n";
    } else {
        out << indent << "\"video_fps\": null,\n";
    }
    out << indent << "\"noise_floor_rms_dbfs\": " << fmt_num(r.noise_floor_rms_dbfs, 2) << ",\n";
    out << indent << "\"noise_floor_peak_dbfs\": " << fmt_num(r.noise_floor_peak_dbfs, 2) << ",\n";
    out << indent << "\"post_onset_rms_dbfs\": " << fmt_num(r.post_onset_rms_dbfs, 2) << ",\n";
    out << indent << "\"analyzed_peak_dbfs\": " << fmt_num(r.analyzed_peak_dbfs, 2);
}

}

bool ReportWriter::write_json(const SyncReport& report,
                              const std::filesystem::path& output_path,
                              std::string& error_out) {
    std::error_code ec;
    if (output_path.has_parent_path()) {
        std::filesystem::create_directories(output_path.parent_path(), ec);
        if (ec) {
            error_out = "No se pudo crear la carpeta de salida: " + ec.message();
            return false;
        }
    }

    std::ofstream out(output_path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        error_out = "No se pudo abrir el archivo JSON para escritura: " + path_to_utf8(output_path);
        return false;
    }
    out.imbue(std::locale::classic());

    out << "{\n";
    out << "  \"generated_at\": \"" << json_escape(report.generated_at_iso) << "\",\n";
    out << "  \"input_root\": \"" << json_escape(path_to_utf8(report.input_root)) << "\",\n";
    out << "  \"offset_convention\": \"timeline_offset_ms = T_primary_ms - T_secondary_ms (Primary placed at 00:00.000). Positive = place secondary later on timeline; Negative = trim secondary head or shift left.\",\n";
    out << "  \"config\": {\n";
    out << "    \"threshold_dbfs\": " << fmt_num(report.config.threshold_dbfs, 2) << ",\n";
    out << "    \"threshold_linear\": " << fmt_num(db_to_linear(report.config.threshold_dbfs), 6) << ",\n";
    out << "    \"confirm_ms\": " << fmt_num(report.config.confirm_ms, 2) << ",\n";
    out << "    \"rms_window_ms\": " << fmt_num(report.config.rms_window_ms, 2) << ",\n";
    out << "    \"hop_ms\": " << fmt_num(report.config.hop_ms, 2) << ",\n";
    out << "    \"enable_dc_filter\": " << (report.config.enable_dc_filter ? "true" : "false") << ",\n";
    out << "    \"backtrack_to_sample\": " << (report.config.backtrack_to_sample ? "true" : "false") << "\n";
    out << "  },\n";

    out << "  \"primary\": {\n";
    write_audio_fields_json(out, report.primary, "    ");
    out << "\n  },\n";

    out << "  \"secondaries\": [\n";
    for (std::size_t i = 0; i < report.secondaries.size(); ++i) {
        const auto& s = report.secondaries[i];
        out << "    {\n";
        write_audio_fields_json(out, s.audio, "      ");
        out << ",\n";
        if (report.primary.ok && report.primary.onset_detected && s.audio.ok && s.audio.onset_detected) {
            out << "      \"timeline_offset_ms\": " << fmt_num(s.timeline_offset_ms, 3) << ",\n";
            out << "      \"timeline_offset_seconds\": " << fmt_num(s.timeline_offset_seconds, 6) << ",\n";
            out << "      \"timeline_offset_timecode\": \""
                << json_escape(format_timecode_ms(s.timeline_offset_ms, true)) << "\",\n";
            out << "      \"place_at_timeline_ms\": " << fmt_num(s.place_at_timeline_ms, 3) << ",\n";
            out << "      \"place_at_timeline_timecode\": \""
                << json_escape(format_timecode_ms(s.place_at_timeline_ms)) << "\",\n";
            out << "      \"trim_clip_head_ms\": " << fmt_num(s.trim_clip_head_ms, 3) << ",\n";
            out << "      \"trim_clip_head_timecode\": \""
                << json_escape(format_timecode_ms(s.trim_clip_head_ms)) << "\",\n";
            if (s.offset_frames.has_value() && s.reference_fps.has_value()) {
                out << "      \"offset_frames\": " << fmt_num(*s.offset_frames, 2) << ",\n";
                out << "      \"reference_fps\": " << fmt_num(*s.reference_fps, 3) << ",\n";
            } else {
                out << "      \"offset_frames\": null,\n";
                out << "      \"reference_fps\": null,\n";
            }
        } else {
            out << "      \"timeline_offset_ms\": null,\n";
            out << "      \"timeline_offset_seconds\": null,\n";
            out << "      \"timeline_offset_timecode\": null,\n";
            out << "      \"place_at_timeline_ms\": null,\n";
            out << "      \"place_at_timeline_timecode\": null,\n";
            out << "      \"trim_clip_head_ms\": null,\n";
            out << "      \"trim_clip_head_timecode\": null,\n";
            out << "      \"offset_frames\": null,\n";
            out << "      \"reference_fps\": null,\n";
        }
        out << "      \"editor_instruction\": \"" << json_escape(s.editor_instruction) << "\"\n";
        out << "    }" << (i + 1 < report.secondaries.size() ? "," : "") << "\n";
    }
    out << "  ]\n";
    out << "}\n";

    if (!out.good()) {
        error_out = "Error escribiendo el archivo JSON: " + path_to_utf8(output_path);
        return false;
    }
    return true;
}

bool ReportWriter::write_csv(const SyncReport& report,
                             const std::filesystem::path& output_path,
                             std::string& error_out) {
    std::error_code ec;
    if (output_path.has_parent_path()) {
        std::filesystem::create_directories(output_path.parent_path(), ec);
        if (ec) {
            error_out = "No se pudo crear la carpeta de salida: " + ec.message();
            return false;
        }
    }

    std::ofstream out(output_path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        error_out = "No se pudo abrir el archivo CSV para escritura: " + path_to_utf8(output_path);
        return false;
    }
    out.imbue(std::locale::classic());

    out << "role,filename,status,audio_start_ms,audio_start_seconds,audio_start_timecode,"
           "timeline_offset_ms,timeline_offset_seconds,timeline_offset_timecode,"
           "place_at_timeline_ms,place_at_timeline_timecode,"
           "trim_clip_head_ms,trim_clip_head_timecode,"
           "offset_frames,reference_fps,noise_floor_rms_dbfs,post_onset_rms_dbfs,editor_instruction\n";

    {
        const auto& p = report.primary;
        const std::string status = !p.ok ? ("ERROR: " + p.error_message)
                                         : (p.onset_detected ? "OK" : "NO_AUDIO_DETECTED");
        out << "primary,"
            << csv_escape(p.filename) << ","
            << csv_escape(status) << ","
            << (p.onset_detected ? fmt_num(p.onset_ms, 3) : "") << ","
            << (p.onset_detected ? fmt_num(p.onset_seconds, 6) : "") << ","
            << (p.onset_detected ? format_timecode_ms(p.onset_ms) : "") << ","
            << "0.000,0.000000,+00:00.000,"
            << "0.000,00:00.000,"
            << "0.000,00:00.000,"
            << "0.00,"
            << (p.video_fps.has_value() ? fmt_num(*p.video_fps, 3) : "") << ","
            << fmt_num(p.noise_floor_rms_dbfs, 2) << ","
            << fmt_num(p.post_onset_rms_dbfs, 2) << ","
            << csv_escape("Clip de referencia principal colocado en 00:00.000.") << "\n";
    }

    for (const auto& s : report.secondaries) {
        const auto& a = s.audio;
        const bool synced = report.primary.ok && report.primary.onset_detected && a.ok && a.onset_detected;
        const std::string status = !a.ok ? ("ERROR: " + a.error_message)
                                         : (a.onset_detected ? "OK" : "NO_AUDIO_DETECTED");
        out << "secondary,"
            << csv_escape(a.filename) << ","
            << csv_escape(status) << ","
            << (a.onset_detected ? fmt_num(a.onset_ms, 3) : "") << ","
            << (a.onset_detected ? fmt_num(a.onset_seconds, 6) : "") << ","
            << (a.onset_detected ? format_timecode_ms(a.onset_ms) : "") << ","
            << (synced ? fmt_num(s.timeline_offset_ms, 3) : "") << ","
            << (synced ? fmt_num(s.timeline_offset_seconds, 6) : "") << ","
            << (synced ? format_timecode_ms(s.timeline_offset_ms, true) : "") << ","
            << (synced ? fmt_num(s.place_at_timeline_ms, 3) : "") << ","
            << (synced ? format_timecode_ms(s.place_at_timeline_ms) : "") << ","
            << (synced ? fmt_num(s.trim_clip_head_ms, 3) : "") << ","
            << (synced ? format_timecode_ms(s.trim_clip_head_ms) : "") << ","
            << ((synced && s.offset_frames.has_value()) ? fmt_num(*s.offset_frames, 2) : "") << ","
            << (s.reference_fps.has_value() ? fmt_num(*s.reference_fps, 3) : "") << ","
            << fmt_num(a.noise_floor_rms_dbfs, 2) << ","
            << fmt_num(a.post_onset_rms_dbfs, 2) << ","
            << csv_escape(s.editor_instruction) << "\n";
    }

    if (!out.good()) {
        error_out = "Error escribiendo el archivo CSV: " + path_to_utf8(output_path);
        return false;
    }
    return true;
}

}
