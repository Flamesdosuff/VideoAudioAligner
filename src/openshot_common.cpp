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
 * Implementacion de utilidades compartidas de OpenShot (.osp): lectura, respaldo,
 * escritura atomica, orden alfanumerico natural y generacion de nodos JSON de archivos y clips.
 */

#include "openshot_common.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <numeric>
#include <random>
#include <sstream>

namespace fs = std::filesystem;

namespace vaa::openshot {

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

std::string normalize_slashes(std::string s) {
    for (char& c : s) {
        if (c == '\\') c = '/';
    }
    return s;
}

std::string canonical_lower_path(const fs::path& p) {
    std::error_code ec;
    const fs::path canon = fs::weakly_canonical(p, ec);
    return to_lower_ascii(normalize_slashes(path_to_utf8(ec ? p : canon)));
}

bool natural_alphanumeric_less(std::string_view a, std::string_view b) {
    auto is_digit = [](char c) { return c >= '0' && c <= '9'; };
    auto to_low = [](char c) -> char {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    };

    std::size_t ia = 0;
    std::size_t ib = 0;

    while (ia < a.size() && ib < b.size()) {
        if (is_digit(a[ia]) && is_digit(b[ib])) {
            const std::size_t start_a = ia;
            const std::size_t start_b = ib;
            while (ia < a.size() && is_digit(a[ia])) ++ia;
            while (ib < b.size() && is_digit(b[ib])) ++ib;

            std::size_t nz_a = start_a;
            while (nz_a < ia && a[nz_a] == '0') ++nz_a;
            std::size_t nz_b = start_b;
            while (nz_b < ib && b[nz_b] == '0') ++nz_b;

            const std::size_t len_a = ia - nz_a;
            const std::size_t len_b = ib - nz_b;
            if (len_a != len_b) {
                return len_a < len_b;
            }
            for (std::size_t k = 0; k < len_a; ++k) {
                if (a[nz_a + k] != b[nz_b + k]) {
                    return a[nz_a + k] < b[nz_b + k];
                }
            }
            continue;
        }

        const char ca = to_low(a[ia]);
        const char cb = to_low(b[ib]);
        if (ca != cb) {
            return ca < cb;
        }
        ++ia;
        ++ib;
    }

    if (ia != a.size() || ib != b.size()) {
        return ia == a.size();
    }
    return a < b;
}

std::int64_t track_number_to_layer(std::int64_t track_or_layer) {
    if (track_or_layer <= 0) {
        return 0;
    }
    if (track_or_layer < 100000) {
        return track_or_layer * kLayerStep;
    }
    return track_or_layer;
}

std::int64_t layer_to_track_number(std::int64_t openshot_layer) {
    if (openshot_layer <= 0) {
        return 0;
    }
    if (openshot_layer >= kLayerStep && (openshot_layer % kLayerStep) == 0) {
        return openshot_layer / kLayerStep;
    }
    return openshot_layer;
}

std::vector<fs::path> list_osp_projects(const fs::path& openshot_dir) {
    std::vector<fs::path> projects;
    std::error_code ec;
    if (!fs::exists(openshot_dir, ec) || !fs::is_directory(openshot_dir, ec)) {
        return projects;
    }
    for (const auto& entry : fs::directory_iterator(openshot_dir, ec)) {
        if (!entry.is_regular_file(ec)) {
            continue;
        }
        const std::string ext = to_lower_ascii(path_to_utf8(entry.path().extension()));
        if (ext == ".osp") {
            projects.push_back(entry.path());
        }
    }
    std::sort(projects.begin(), projects.end(), [](const fs::path& a, const fs::path& b) {
        return natural_alphanumeric_less(path_to_utf8(a.filename()), path_to_utf8(b.filename()));
    });
    return projects;
}

bool load_osp_root(const fs::path& osp_path,
                   JsonValue& out_root,
                   int& out_fps_num,
                   int& out_fps_den,
                   double& out_fps,
                   std::string& out_error) {
    std::ifstream in(osp_path, std::ios::binary);
    if (!in.is_open()) {
        out_error = "No se pudo abrir el archivo .osp: " + path_to_utf8(osp_path);
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string content = ss.str();

    std::string parse_err;
    if (!JsonValue::parse(content, out_root, parse_err)) {
        out_error = "El archivo .osp no contiene JSON valido: " + parse_err;
        return false;
    }

    if (!out_root.is_object()) {
        out_error = "Estructura raiz del .osp invalida (se esperaba un objeto JSON).";
        return false;
    }

    const JsonValue* files_val = out_root.find("files");
    const JsonValue* clips_val = out_root.find("clips");
    const JsonValue* fps_val = out_root.find("fps");

    if (!files_val || !files_val->is_array()) {
        out_error = "El proyecto .osp no contiene la seccion 'files'.";
        return false;
    }
    if (!clips_val || !clips_val->is_array()) {
        out_error = "El proyecto .osp no contiene la seccion 'clips'.";
        return false;
    }
    if (!fps_val || !fps_val->is_object() ||
        !fps_val->find("num") || !fps_val->find("den") ||
        fps_val->find("den")->as_double(0.0) <= 0.0) {
        out_error = "El proyecto .osp no contiene configuracion valida de 'fps'.";
        return false;
    }

    out_fps_num = static_cast<int>(fps_val->find("num")->as_int64(30));
    out_fps_den = static_cast<int>(fps_val->find("den")->as_int64(1));
    out_fps = static_cast<double>(out_fps_num) / static_cast<double>(out_fps_den);
    return true;
}

bool save_osp_root(const fs::path& osp_path,
                   const JsonValue& root,
                   bool create_backup,
                   fs::path& out_backup_path,
                   std::string& out_error) {
    std::error_code ec;
    if (create_backup) {
        fs::path bak_path = osp_path;
        bak_path += ".bak";
        fs::copy_file(osp_path, bak_path, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            out_error =
                "No se pudo crear el respaldo previo (" + path_to_utf8(bak_path) + "): " + ec.message();
            return false;
        }
        out_backup_path = bak_path;
    }

    fs::path tmp_path = osp_path;
    tmp_path += ".tmp";
    {
        std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            out_error =
                "No se pudo crear archivo temporal para guardar: " + path_to_utf8(tmp_path);
            return false;
        }
        const std::string serialized = root.dump(1);
        out.write(serialized.data(), static_cast<std::streamsize>(serialized.size()));
        out.flush();
        if (!out.good()) {
            out_error = "Error escribiendo el archivo .osp modificado.";
            return false;
        }
    }

    fs::rename(tmp_path, osp_path, ec);
    if (ec) {
        ec.clear();
        fs::copy_file(tmp_path, osp_path, fs::copy_options::overwrite_existing, ec);
        std::error_code rm_ec;
        fs::remove(tmp_path, rm_ec);
        if (ec) {
            out_error =
                "No se pudo reemplazar el archivo .osp original: " + ec.message();
            return false;
        }
    }
    return true;
}

bool has_valid_media_metadata(const JsonValue& media_obj) {
    if (!media_obj.is_object()) {
        return false;
    }
    const JsonValue* path_v = media_obj.find("path");
    const JsonValue* pf_v = media_obj.find("pixel_format");
    const JsonValue* pr_v = media_obj.find("pixel_ratio");
    if (!path_v || !path_v->is_string() || path_v->as_string().empty()) {
        return false;
    }
    if (!pf_v || !pf_v->is_number()) {
        return false;
    }
    if (!pr_v || !pr_v->is_object()) {
        return false;
    }
    const JsonValue* num_v = pr_v->find("num");
    const JsonValue* den_v = pr_v->find("den");
    if (!num_v || !num_v->is_number() || !den_v || !den_v->is_number()) {
        return false;
    }
    return true;
}

double quantize_time_sec(double seconds, double project_fps, bool snap_to_fps) {
    if (!std::isfinite(seconds) || seconds <= 0.0) {
        return 0.0;
    }
    if (snap_to_fps && project_fps > 0.0) {
        const double frames = std::round(seconds * project_fps);
        return frames / project_fps;
    }
    return std::round(seconds * 1000.0) / 1000.0;
}

JsonValue make_time_json(double seconds, bool snap_to_fps) {
    if (std::abs(seconds) < 1e-9) {
        return JsonValue::make_int(0);
    }
    return JsonValue::make_number(seconds, snap_to_fps ? 12 : 3);
}

std::string generate_id(std::set<std::string>& used_ids) {
    static constexpr char kChars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    static thread_local std::mt19937 rng{std::random_device{}()};
    std::uniform_int_distribution<std::size_t> dist(0, sizeof(kChars) - 2);

    for (int attempt = 0; attempt < 1000; ++attempt) {
        std::string id(10, 'A');
        for (char& c : id) {
            c = kChars[dist(rng)];
        }
        if (used_ids.insert(id).second) {
            return id;
        }
    }
    std::string fallback = "AVA" + std::to_string(used_ids.size());
    used_ids.insert(fallback);
    return fallback;
}

JsonValue make_keyframe(double y_val) {
    JsonValue co = JsonValue::make_object();
    co.set("X", JsonValue::make_raw_number("1.0", 1.0));
    co.set("Y", JsonValue::make_number(y_val, 6));

    JsonValue hl = JsonValue::make_object();
    hl.set("X", JsonValue::make_raw_number("0.5", 0.5));
    hl.set("Y", JsonValue::make_raw_number("1.0", 1.0));

    JsonValue hr = JsonValue::make_object();
    hr.set("X", JsonValue::make_raw_number("0.5", 0.5));
    hr.set("Y", JsonValue::make_raw_number("0.0", 0.0));

    JsonValue pt = JsonValue::make_object();
    pt.set("co", std::move(co));
    pt.set("handle_left", std::move(hl));
    pt.set("handle_right", std::move(hr));
    pt.set("handle_type", JsonValue::make_int(0));
    pt.set("interpolation", JsonValue::make_int(0));

    JsonValue points = JsonValue::make_array();
    points.as_array().push_back(std::move(pt));

    JsonValue prop = JsonValue::make_object();
    prop.set("Points", std::move(points));
    return prop;
}

JsonValue build_file_entry(const OrdenarMediaItem& item,
                           const fs::path& osp_dir,
                           std::set<std::string>& used_ids) {
    std::error_code ec;
    const fs::path canon_file = fs::weakly_canonical(item.file_path, ec);
    const fs::path target_file = ec ? item.file_path : canon_file;
    ec.clear();
    const fs::path canon_dir = fs::weakly_canonical(osp_dir, ec);
    const fs::path base_dir = ec ? osp_dir : canon_dir;
    ec.clear();
    const fs::path rel = fs::relative(target_file, base_dir, ec);
    const std::string osp_path_str =
        (!ec && !rel.empty()) ? normalize_slashes(path_to_utf8(rel))
                              : normalize_slashes(path_to_utf8(target_file));

    const int w = std::max(1, item.width);
    const int h = std::max(1, item.height);
    const int g = std::max(1, std::gcd(w, h));
    const int fps_num = item.fps_num > 0 ? item.fps_num : 30;
    const int fps_den = item.fps_den > 0 ? item.fps_den : 1;

    JsonValue audio_tb = JsonValue::make_object();
    audio_tb.set("den", JsonValue::make_int(item.has_audio && item.sample_rate > 0 ? item.sample_rate : 1));
    audio_tb.set("num", JsonValue::make_int(1));

    JsonValue display_ratio = JsonValue::make_object();
    display_ratio.set("den", JsonValue::make_int(h / g));
    display_ratio.set("num", JsonValue::make_int(w / g));

    JsonValue fps = JsonValue::make_object();
    fps.set("den", JsonValue::make_int(fps_den));
    fps.set("num", JsonValue::make_int(fps_num));

    JsonValue pixel_ratio = JsonValue::make_object();
    pixel_ratio.set("den", JsonValue::make_int(1));
    pixel_ratio.set("num", JsonValue::make_int(1));

    JsonValue video_tb = JsonValue::make_object();
    video_tb.set("den", JsonValue::make_int(fps_num));
    video_tb.set("num", JsonValue::make_int(fps_den));

    const std::string file_id = generate_id(used_ids);

    JsonValue f = JsonValue::make_object();
    f.set("acodec", JsonValue::make_string(item.acodec));
    f.set("audio_bit_rate", JsonValue::make_int(item.audio_bit_rate));
    f.set("audio_stream_index", JsonValue::make_int(item.has_audio ? 1 : -1));
    f.set("audio_timebase", std::move(audio_tb));
    f.set("channel_layout", JsonValue::make_int(item.has_audio ? (item.channels == 1 ? 4 : 3) : 4));
    f.set("channels", JsonValue::make_int(item.has_audio ? item.channels : 0));
    f.set("display_ratio", std::move(display_ratio));
    if (item.is_image) {
        f.set("duration", JsonValue::make_raw_number("3600.0", 3600.0));
    } else {
        f.set("duration", JsonValue::make_number(item.duration_seconds, 6));
    }
    f.set("file_size", JsonValue::make_string(std::to_string(item.file_size)));
    f.set("fps", std::move(fps));
    f.set("has_audio", JsonValue::make_bool(item.has_audio));
    f.set("has_single_image", JsonValue::make_bool(item.is_image));
    f.set("has_video", JsonValue::make_bool(item.has_video));
    f.set("height", JsonValue::make_int(item.has_video ? h : 0));
    f.set("interlaced_frame", JsonValue::make_bool(false));
    f.set("metadata", JsonValue::make_object());
    f.set("path", JsonValue::make_string(osp_path_str));
    f.set("pixel_format", JsonValue::make_int(item.use_qt_image_reader ? -1 : 0));
    f.set("pixel_ratio", std::move(pixel_ratio));
    f.set("sample_rate", JsonValue::make_int(item.has_audio ? item.sample_rate : 0));
    f.set("top_field_first", JsonValue::make_bool(true));
    f.set("type", JsonValue::make_string(item.use_qt_image_reader ? "QtImageReader" : "FFmpegReader"));
    f.set("vcodec", JsonValue::make_string(item.vcodec));
    f.set("video_bit_rate", JsonValue::make_int(item.video_bit_rate));
    if (item.is_image && item.use_qt_image_reader) {
        f.set("video_length", JsonValue::make_string("108000"));
        f.set("video_stream_index", JsonValue::make_int(-1));
    } else if (item.is_image) {
        f.set("video_length", JsonValue::make_string("1"));
        f.set("video_stream_index", JsonValue::make_int(0));
    } else {
        const std::int64_t est_frames = std::max<std::int64_t>(
            1, static_cast<std::int64_t>(std::llround(item.duration_seconds * fps_num / fps_den)));
        f.set("video_length", JsonValue::make_string(std::to_string(est_frames)));
        f.set("video_stream_index", JsonValue::make_int(item.has_video ? 0 : -1));
    }
    f.set("video_timebase", std::move(video_tb));
    f.set("width", JsonValue::make_int(item.has_video ? w : 0));
    f.set("media_type", JsonValue::make_string(item.media_type));
    f.set("id", JsonValue::make_string(file_id));
    return f;
}

JsonValue build_clip_entry(const JsonValue& file_obj,
                           const std::string& filename,
                           std::int64_t layer_num,
                           double position_sec,
                           double start_sec,
                           bool snap_to_fps,
                           std::set<std::string>& used_ids,
                           double explicit_end_sec) {
    const double duration = file_obj.find("duration") ? file_obj.find("duration")->as_double(0.0) : 0.0;
    const std::string file_id = file_obj.find("id") ? file_obj.find("id")->as_string() : "";
    const std::string image = file_obj.find("image") ? file_obj.find("image")->as_string() : "";

    JsonValue reader = file_obj;
    reader.erase("image");

    JsonValue wave_color = JsonValue::make_object();
    wave_color.set("alpha", make_keyframe(255.0));
    wave_color.set("blue", make_keyframe(255.0));
    wave_color.set("green", make_keyframe(123.0));
    wave_color.set("red", make_keyframe(0.0));

    JsonValue clip = JsonValue::make_object();
    clip.set("alpha", make_keyframe(1.0));
    clip.set("anchor", JsonValue::make_int(0));
    clip.set("channel_filter", make_keyframe(-1.0));
    clip.set("channel_mapping", make_keyframe(-1.0));
    clip.set("display", JsonValue::make_int(0));
    if (const JsonValue* dur_val = file_obj.find("duration"); dur_val && dur_val->is_number()) {
        clip.set("duration", *dur_val);
    } else {
        clip.set("duration", JsonValue::make_number(duration, 6));
    }
    clip.set("effects", JsonValue::make_array());
    if (explicit_end_sec > 0.0) {
        clip.set("end", make_time_json(explicit_end_sec, snap_to_fps));
    } else if (const JsonValue* dur_val = file_obj.find("duration"); dur_val && dur_val->is_number()) {
        clip.set("end", *dur_val);
    } else {
        clip.set("end", JsonValue::make_number(duration, 6));
    }
    clip.set("gravity", JsonValue::make_int(4));
    clip.set("has_audio", make_keyframe(-1.0));
    clip.set("has_video", make_keyframe(-1.0));
    clip.set("id", JsonValue::make_string(generate_id(used_ids)));
    clip.set("layer", JsonValue::make_int(layer_num));
    clip.set("location_x", make_keyframe(0.0));
    clip.set("location_y", make_keyframe(0.0));
    clip.set("mixing", JsonValue::make_int(0));
    clip.set("origin_x", make_keyframe(0.5));
    clip.set("origin_y", make_keyframe(0.5));
    clip.set("parentObjectId", JsonValue::make_string(""));
    clip.set("perspective_c1_x", make_keyframe(-1.0));
    clip.set("perspective_c1_y", make_keyframe(-1.0));
    clip.set("perspective_c2_x", make_keyframe(-1.0));
    clip.set("perspective_c2_y", make_keyframe(-1.0));
    clip.set("perspective_c3_x", make_keyframe(-1.0));
    clip.set("perspective_c3_y", make_keyframe(-1.0));
    clip.set("perspective_c4_x", make_keyframe(-1.0));
    clip.set("perspective_c4_y", make_keyframe(-1.0));
    clip.set("position", make_time_json(position_sec, snap_to_fps));
    clip.set("reader", std::move(reader));
    clip.set("rotation", make_keyframe(0.0));
    clip.set("scale", JsonValue::make_int(1));
    clip.set("scale_x", make_keyframe(1.0));
    clip.set("scale_y", make_keyframe(1.0));
    clip.set("shear_x", make_keyframe(0.0));
    clip.set("shear_y", make_keyframe(0.0));
    clip.set("start", make_time_json(start_sec, snap_to_fps));
    clip.set("time", make_keyframe(1.0));
    clip.set("volume", make_keyframe(1.0));
    clip.set("wave_color", std::move(wave_color));
    clip.set("waveform", JsonValue::make_bool(false));
    clip.set("file_id", JsonValue::make_string(file_id));
    clip.set("title", JsonValue::make_string(filename));
    if (!image.empty()) {
        clip.set("image", JsonValue::make_string(image));
    }
    return clip;
}

}
