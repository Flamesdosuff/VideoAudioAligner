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
 * Implementacion del decodificador FFmpeg: abre archivos multimedia, convierte el audio
 * a PCM mono Float32 respetando timestamps reales y alimenta al detector de inicio de audio.
 */

#include "ffmpeg_audio_analyzer.hpp"
#include "audio_onset_detector.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

namespace vaa {

namespace {

std::string av_error_to_string(int errnum) {
    char buf[AV_ERROR_MAX_STRING_SIZE] = {0};
    av_strerror(errnum, buf, sizeof(buf));
    return std::string(buf);
}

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

struct CodecCtxDeleter {
    void operator()(AVCodecContext* ctx) const {
        if (ctx) {
            avcodec_free_context(&ctx);
        }
    }
};

struct SwrCtxDeleter {
    void operator()(SwrContext* ctx) const {
        if (ctx) {
            swr_free(&ctx);
        }
    }
};

struct PacketDeleter {
    void operator()(AVPacket* pkt) const {
        if (pkt) {
            av_packet_free(&pkt);
        }
    }
};

struct FrameDeleter {
    void operator()(AVFrame* frame) const {
        if (frame) {
            av_frame_free(&frame);
        }
    }
};

using FormatCtxPtr = std::unique_ptr<AVFormatContext, FormatCtxDeleter>;
using CodecCtxPtr = std::unique_ptr<AVCodecContext, CodecCtxDeleter>;
using SwrCtxPtr = std::unique_ptr<SwrContext, SwrCtxDeleter>;
using PacketPtr = std::unique_ptr<AVPacket, PacketDeleter>;
using FramePtr = std::unique_ptr<AVFrame, FrameDeleter>;

}

std::string FFmpegAudioAnalyzer::ffmpeg_version_string() {
    std::ostringstream oss;
    oss << "libavformat " << AV_VERSION_MAJOR(avformat_version()) << "."
        << AV_VERSION_MINOR(avformat_version()) << "." << AV_VERSION_MICRO(avformat_version())
        << ", libavcodec " << AV_VERSION_MAJOR(avcodec_version()) << "."
        << AV_VERSION_MINOR(avcodec_version()) << "." << AV_VERSION_MICRO(avcodec_version())
        << ", libswresample " << AV_VERSION_MAJOR(swresample_version()) << "."
        << AV_VERSION_MINOR(swresample_version()) << "." << AV_VERSION_MICRO(swresample_version());
    return oss.str();
}

AudioStartResult FFmpegAudioAnalyzer::analyze_file(const std::filesystem::path& file_path,
                                                   const DetectorConfig& config) {
    AudioStartResult result;
    result.file_path = file_path;
    result.filename = path_to_utf8(file_path.filename());

    av_log_set_level(config.verbose ? AV_LOG_WARNING : AV_LOG_ERROR);

    const std::string utf8_path = path_to_utf8(file_path);

    AVFormatContext* raw_fmt_ctx = nullptr;
    int ret = avformat_open_input(&raw_fmt_ctx, utf8_path.c_str(), nullptr, nullptr);
    if (ret < 0) {
        result.error_message = "No se pudo abrir el archivo: " + av_error_to_string(ret);
        return result;
    }
    FormatCtxPtr fmt_ctx(raw_fmt_ctx);

    ret = avformat_find_stream_info(fmt_ctx.get(), nullptr);
    if (ret < 0) {
        result.error_message =
            "No se pudo leer la informacion de streams: " + av_error_to_string(ret);
        return result;
    }

    const AVCodec* decoder = nullptr;
    const int audio_stream_idx =
        av_find_best_stream(fmt_ctx.get(), AVMEDIA_TYPE_AUDIO, -1, -1, &decoder, 0);
    if (audio_stream_idx < 0 || !decoder) {
        result.error_message = "El archivo no contiene una pista de audio decodificable (" +
                               av_error_to_string(audio_stream_idx) + ").";
        return result;
    }

    AVStream* audio_stream = fmt_ctx->streams[audio_stream_idx];

    const int video_stream_idx =
        av_find_best_stream(fmt_ctx.get(), AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    AVStream* video_stream =
        (video_stream_idx >= 0) ? fmt_ctx->streams[video_stream_idx] : nullptr;

    if (video_stream) {
        const AVRational fps_q = av_guess_frame_rate(fmt_ctx.get(), video_stream, nullptr);
        if (fps_q.num > 0 && fps_q.den > 0) {
            const double fps = av_q2d(fps_q);
            if (std::isfinite(fps) && fps > 0.0 && fps < 1000.0) {
                result.video_fps = fps;
            }
        }
    }

    if (fmt_ctx->duration != AV_NOPTS_VALUE && fmt_ctx->duration > 0) {
        result.duration_seconds =
            static_cast<double>(fmt_ctx->duration) / static_cast<double>(AV_TIME_BASE);
    } else if (audio_stream->duration != AV_NOPTS_VALUE && audio_stream->duration > 0) {
        result.duration_seconds =
            static_cast<double>(audio_stream->duration) * av_q2d(audio_stream->time_base);
    }

    double clip_origin_sec = 0.0;
    if (video_stream && video_stream->start_time != AV_NOPTS_VALUE) {
        clip_origin_sec =
            static_cast<double>(video_stream->start_time) * av_q2d(video_stream->time_base);
    } else if (fmt_ctx->start_time != AV_NOPTS_VALUE && fmt_ctx->start_time > 0) {
        clip_origin_sec =
            static_cast<double>(fmt_ctx->start_time) / static_cast<double>(AV_TIME_BASE);
    }

    CodecCtxPtr codec_ctx(avcodec_alloc_context3(decoder));
    if (!codec_ctx) {
        result.error_message = "No se pudo reservar AVCodecContext.";
        return result;
    }

    ret = avcodec_parameters_to_context(codec_ctx.get(), audio_stream->codecpar);
    if (ret < 0) {
        result.error_message =
            "Error copiando parametros del codec de audio: " + av_error_to_string(ret);
        return result;
    }
    codec_ctx->pkt_timebase = audio_stream->time_base;

    ret = avcodec_open2(codec_ctx.get(), decoder, nullptr);
    if (ret < 0) {
        result.error_message = "Error abriendo decodificador de audio: " + av_error_to_string(ret);
        return result;
    }

    const int out_sample_rate = codec_ctx->sample_rate > 0 ? codec_ctx->sample_rate : 48000;
    result.sample_rate = out_sample_rate;
    result.audio_codec = decoder->name ? decoder->name : "unknown";

    SwrContext* raw_swr = nullptr;
#if LIBSWRESAMPLE_VERSION_INT >= AV_VERSION_INT(4, 7, 0)
    AVChannelLayout out_ch_layout = AV_CHANNEL_LAYOUT_MONO;
    AVChannelLayout in_ch_layout{};
    if (codec_ctx->ch_layout.nb_channels > 0) {
        ret = av_channel_layout_copy(&in_ch_layout, &codec_ctx->ch_layout);
        if (ret < 0) {
            result.error_message =
                "Error copiando channel layout de entrada: " + av_error_to_string(ret);
            return result;
        }
    } else {
        av_channel_layout_default(&in_ch_layout, 2);
    }
    result.channels = in_ch_layout.nb_channels;

    ret = swr_alloc_set_opts2(&raw_swr,
                              &out_ch_layout,
                              AV_SAMPLE_FMT_FLT,
                              out_sample_rate,
                              &in_ch_layout,
                              codec_ctx->sample_fmt,
                              codec_ctx->sample_rate,
                              0,
                              nullptr);
    av_channel_layout_uninit(&in_ch_layout);
    av_channel_layout_uninit(&out_ch_layout);
    if (ret < 0 || !raw_swr) {
        result.error_message = "Error configurando SwrContext: " + av_error_to_string(ret);
        return result;
    }
#else
    const int in_channels = codec_ctx->channels > 0 ? codec_ctx->channels : 2;
    result.channels = in_channels;
    const int64_t in_ch_layout = codec_ctx->channel_layout != 0
                                     ? static_cast<int64_t>(codec_ctx->channel_layout)
                                     : av_get_default_channel_layout(in_channels);
    raw_swr = swr_alloc_set_opts(nullptr,
                                 AV_CH_LAYOUT_MONO,
                                 AV_SAMPLE_FMT_FLT,
                                 out_sample_rate,
                                 in_ch_layout,
                                 codec_ctx->sample_fmt,
                                 codec_ctx->sample_rate,
                                 0,
                                 nullptr);
    if (!raw_swr) {
        result.error_message = "Error reservando SwrContext.";
        return result;
    }
#endif
    SwrCtxPtr swr(raw_swr);

    ret = swr_init(swr.get());
    if (ret < 0) {
        result.error_message = "Error inicializando SwrContext: " + av_error_to_string(ret);
        return result;
    }

    PacketPtr packet(av_packet_alloc());
    FramePtr frame(av_frame_alloc());
    if (!packet || !frame) {
        result.error_message = "No se pudo reservar AVPacket/AVFrame.";
        return result;
    }

    AudioOnsetDetector detector(out_sample_rate, config);
    std::vector<float> mono_buffer;
    double fallback_time_sec = 0.0;
    const double audio_tb = av_q2d(audio_stream->time_base);

    auto process_decoded_frame = [&](AVFrame* decoded_frame) -> bool {
        const std::int64_t buffered_before = swr_get_delay(swr.get(), out_sample_rate);
        const int max_out = swr_get_out_samples(swr.get(), decoded_frame->nb_samples);
        if (max_out <= 0) {
            return true;
        }
        if (static_cast<int>(mono_buffer.size()) < max_out) {
            mono_buffer.resize(static_cast<std::size_t>(max_out));
        }

        uint8_t* out_planes[1] = {reinterpret_cast<uint8_t*>(mono_buffer.data())};
        const int converted =
            swr_convert(swr.get(),
                        out_planes,
                        max_out,
                        const_cast<const uint8_t**>(decoded_frame->extended_data),
                        decoded_frame->nb_samples);
        if (converted < 0) {
            result.error_message =
                "Error en swr_convert: " + av_error_to_string(converted);
            return false;
        }
        if (converted == 0) {
            return true;
        }

        double first_out_sec = fallback_time_sec;
        const std::int64_t ts = decoded_frame->best_effort_timestamp;
        if (ts != AV_NOPTS_VALUE) {
            const double frame_sec = static_cast<double>(ts) * audio_tb - clip_origin_sec;
            first_out_sec =
                frame_sec - static_cast<double>(buffered_before) / static_cast<double>(out_sample_rate);
        }

        detector.push_samples(mono_buffer.data(),
                              static_cast<std::size_t>(converted),
                              first_out_sec);
        fallback_time_sec =
            first_out_sec + static_cast<double>(converted) / static_cast<double>(out_sample_rate);
        return true;
    };

    auto drain_decoder = [&]() -> bool {
        while (true) {
            const int recv_ret = avcodec_receive_frame(codec_ctx.get(), frame.get());
            if (recv_ret == AVERROR(EAGAIN) || recv_ret == AVERROR_EOF) {
                break;
            }
            if (recv_ret < 0) {
                result.error_message =
                    "Error decodificando frame de audio: " + av_error_to_string(recv_ret);
                return false;
            }
            const bool ok = process_decoded_frame(frame.get());
            av_frame_unref(frame.get());
            if (!ok) {
                return false;
            }
            if (!config.full_scan && detector.ready_for_early_stop()) {
                break;
            }
        }
        return true;
    };

    bool early_stopped = false;
    while (av_read_frame(fmt_ctx.get(), packet.get()) >= 0) {
        if (packet->stream_index == audio_stream_idx) {
            const int send_ret = avcodec_send_packet(codec_ctx.get(), packet.get());
            av_packet_unref(packet.get());
            if (send_ret < 0 && send_ret != AVERROR(EAGAIN)) {
                if (config.verbose) {
                    result.error_message = av_error_to_string(send_ret);
                }
                continue;
            }
            if (!drain_decoder()) {
                return result;
            }
            if (!config.full_scan && detector.ready_for_early_stop()) {
                early_stopped = true;
                break;
            }
        } else {
            av_packet_unref(packet.get());
        }
    }

    if (!early_stopped) {
        avcodec_send_packet(codec_ctx.get(), nullptr);
        if (!drain_decoder()) {
            return result;
        }

        const int remaining = swr_get_out_samples(swr.get(), 0);
        if (remaining > 0) {
            if (static_cast<int>(mono_buffer.size()) < remaining) {
                mono_buffer.resize(static_cast<std::size_t>(remaining));
            }
            uint8_t* out_planes[1] = {reinterpret_cast<uint8_t*>(mono_buffer.data())};
            const int flushed = swr_convert(swr.get(), out_planes, remaining, nullptr, 0);
            if (flushed > 0) {
                detector.push_samples(mono_buffer.data(),
                                      static_cast<std::size_t>(flushed),
                                      fallback_time_sec);
            }
        }
    }

    detector.finalize();

    result.ok = true;
    result.error_message.clear();
    result.onset_detected = detector.is_confirmed();
    if (result.onset_detected) {
        result.onset_seconds = detector.onset_seconds();
        result.onset_ms = detector.onset_ms();
    }
    result.noise_floor_rms_dbfs = detector.noise_floor_rms_dbfs();
    result.noise_floor_peak_dbfs = detector.noise_floor_peak_dbfs();
    result.post_onset_rms_dbfs = detector.post_onset_rms_dbfs();
    result.analyzed_peak_dbfs = detector.overall_peak_dbfs();

    return result;
}

}
