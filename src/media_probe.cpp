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
 * Implementacion del lector de metadatos con FFmpeg para imagenes, videos y audios
 * usados al construir entradas validas de OpenShot (.osp).
 */

#include "media_probe.hpp"

#include <memory>
#include <string>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
}

namespace vaa {

namespace {

std::string path_to_utf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

struct FormatCtxDeleter {
    void operator()(AVFormatContext* ctx) const {
        if (ctx) {
            avformat_close_input(&ctx);
        }
    }
};

using FormatCtxPtr = std::unique_ptr<AVFormatContext, FormatCtxDeleter>;

}

OrdenarMediaItem MediaProbe::probe_file(const std::filesystem::path& file_path) {
    OrdenarMediaItem item;
    item.file_path = file_path;
    item.filename = path_to_utf8(file_path.filename());

    std::error_code ec;
    const auto sz = std::filesystem::file_size(file_path, ec);
    if (!ec) {
        item.file_size = static_cast<std::uint64_t>(sz);
    }

    std::string ext = path_to_utf8(file_path.extension());
    for (char& c : ext) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }

    const bool qt_image_ext = (ext == ".png" || ext == ".jpg" || ext == ".jpeg" ||
                               ext == ".bmp" || ext == ".gif" || ext == ".tif" ||
                               ext == ".tiff" || ext == ".svg");
    const bool webp_ext = (ext == ".webp");
    const bool audio_only_ext = (ext == ".wav" || ext == ".mp3" || ext == ".flac" ||
                                 ext == ".aac" || ext == ".m4a" || ext == ".ogg" ||
                                 ext == ".opus" || ext == ".aif" || ext == ".aiff" ||
                                 ext == ".wma");

    if (qt_image_ext || webp_ext) {
        item.is_image = true;
        item.media_type = "image";
        item.use_qt_image_reader = qt_image_ext;
        item.duration_seconds = 3600.0;
        item.has_video = true;
        item.has_audio = false;
        item.fps_num = webp_ext ? 25 : 30;
        item.fps_den = 1;
        if (webp_ext) {
            item.vcodec = "webp";
        }
    } else if (audio_only_ext) {
        item.is_image = false;
        item.media_type = "audio";
        item.use_qt_image_reader = false;
        item.has_video = false;
        item.has_audio = true;
        item.duration_seconds = 0.0;
    } else {
        item.is_image = false;
        item.media_type = "video";
        item.use_qt_image_reader = false;
        item.has_video = true;
        item.has_audio = false;
        item.duration_seconds = 0.0;
    }

    av_log_set_level(AV_LOG_QUIET);
    const std::string utf8_path = path_to_utf8(file_path);
    AVFormatContext* raw_fmt = nullptr;
    if (avformat_open_input(&raw_fmt, utf8_path.c_str(), nullptr, nullptr) < 0 || !raw_fmt) {
        return item;
    }
    FormatCtxPtr fmt_ctx(raw_fmt);
    if (avformat_find_stream_info(fmt_ctx.get(), nullptr) < 0) {
        return item;
    }

    const int v_idx = av_find_best_stream(fmt_ctx.get(), AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (v_idx >= 0) {
        AVStream* vs = fmt_ctx->streams[v_idx];
        if (vs->codecpar->width > 0 && vs->codecpar->height > 0) {
            item.width = vs->codecpar->width;
            item.height = vs->codecpar->height;
        }
        if (!item.is_image) {
            item.has_video = true;
            const AVCodec* vdec = avcodec_find_decoder(vs->codecpar->codec_id);
            if (vdec && vdec->name) {
                item.vcodec = vdec->name;
            }
            item.video_bit_rate = vs->codecpar->bit_rate;
            const AVRational fps_q = av_guess_frame_rate(fmt_ctx.get(), vs, nullptr);
            if (fps_q.num > 0 && fps_q.den > 0) {
                item.fps_num = fps_q.num;
                item.fps_den = fps_q.den;
            }
        }
    }

    const int a_idx = av_find_best_stream(fmt_ctx.get(), AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    if (a_idx >= 0 && !item.is_image) {
        AVStream* as = fmt_ctx->streams[a_idx];
        item.has_audio = true;
        const AVCodec* adec = avcodec_find_decoder(as->codecpar->codec_id);
        if (adec && adec->name) {
            item.acodec = adec->name;
        }
        item.sample_rate = as->codecpar->sample_rate;
        item.audio_bit_rate = as->codecpar->bit_rate;
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(59, 37, 100)
        item.channels = as->codecpar->ch_layout.nb_channels;
#else
        item.channels = as->codecpar->channels;
#endif
    }

    if (!item.is_image) {
        if (fmt_ctx->duration != AV_NOPTS_VALUE && fmt_ctx->duration > 0) {
            item.duration_seconds =
                static_cast<double>(fmt_ctx->duration) / static_cast<double>(AV_TIME_BASE);
        } else if (v_idx >= 0 && fmt_ctx->streams[v_idx]->duration != AV_NOPTS_VALUE) {
            item.duration_seconds = static_cast<double>(fmt_ctx->streams[v_idx]->duration) *
                                    av_q2d(fmt_ctx->streams[v_idx]->time_base);
        } else if (a_idx >= 0 && fmt_ctx->streams[a_idx]->duration != AV_NOPTS_VALUE) {
            item.duration_seconds = static_cast<double>(fmt_ctx->streams[a_idx]->duration) *
                                    av_q2d(fmt_ctx->streams[a_idx]->time_base);
        }
        if (item.duration_seconds <= 0.0) {
            item.duration_seconds = 10.0;
        }
    }

    return item;
}

}
