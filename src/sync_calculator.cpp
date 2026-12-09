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
 * Implementacion del calculo de offset de linea de tiempo entre el video primario
 * y cada secundario, incluyendo posicion, recorte inicial, frames e instrucciones.
 */

#include "sync_calculator.hpp"
#include "time_format.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>

namespace vaa {

SyncEntry compute_sync_entry(const AudioStartResult& primary,
                             const AudioStartResult& secondary) {
    SyncEntry entry;
    entry.audio = secondary;

    if (!primary.ok || !primary.onset_detected || !secondary.ok || !secondary.onset_detected) {
        entry.editor_instruction =
            "No se pudo calcular el offset (audio no detectado o error de lectura).";
        return entry;
    }

    entry.timeline_offset_ms = primary.onset_ms - secondary.onset_ms;
    entry.timeline_offset_seconds = entry.timeline_offset_ms / 1000.0;

    if (std::abs(entry.timeline_offset_ms) < 0.0005) {
        entry.timeline_offset_ms = 0.0;
        entry.timeline_offset_seconds = 0.0;
    }

    if (entry.timeline_offset_ms > 0.0) {
        entry.place_at_timeline_ms = entry.timeline_offset_ms;
        entry.trim_clip_head_ms = 0.0;
    } else if (entry.timeline_offset_ms < 0.0) {
        entry.place_at_timeline_ms = 0.0;
        entry.trim_clip_head_ms = -entry.timeline_offset_ms;
    }

    if (primary.video_fps.has_value()) {
        entry.reference_fps = primary.video_fps;
    } else if (secondary.video_fps.has_value()) {
        entry.reference_fps = secondary.video_fps;
    }
    if (entry.reference_fps.has_value()) {
        entry.offset_frames = entry.timeline_offset_seconds * (*entry.reference_fps);
    }

    std::ostringstream instr;
    const long long rounded_ms = std::llround(entry.timeline_offset_ms);
    if (rounded_ms == 0) {
        instr << "Colocar en 00:00.000 (ya sincronizado con primary, diferencia < 0.5 ms).";
    } else if (entry.timeline_offset_ms > 0.0) {
        instr << "Colocar el inicio del clip en "
              << format_timecode_ms(entry.place_at_timeline_ms) << " ("
              << format_seconds(entry.timeline_offset_seconds, 3, true)
              << ") en la linea de tiempo (sin recorte).";
    } else {
        instr << "Recortar " << format_timecode_ms(entry.trim_clip_head_ms) << " ("
              << format_seconds(entry.trim_clip_head_ms / 1000.0, 3)
              << ") del inicio del clip (In-point = "
              << format_timecode_ms(entry.trim_clip_head_ms)
              << ") y colocarlo en 00:00.000, o desplazar "
              << format_seconds(entry.timeline_offset_seconds, 3, true)
              << " respecto a primary.";
    }

    if (entry.offset_frames.has_value() && entry.reference_fps.has_value() && rounded_ms != 0) {
        instr << " [~" << std::fixed << std::setprecision(1) << std::showpos
              << *entry.offset_frames << std::noshowpos << " frames @ "
              << std::setprecision(2) << *entry.reference_fps << " fps]";
    }

    entry.editor_instruction = instr.str();
    return entry;
}

}
