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
 * Funciones auxiliares para convertir entre dBFS y amplitud lineal,
 * asi como formatear tiempos en milisegundos, segundos y formato MM:SS.mmm.
 */

#pragma once

#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>
#include <string>

namespace vaa {

inline double db_to_linear(double dbfs) {
    return std::pow(10.0, dbfs / 20.0);
}

inline double linear_to_db(double amplitude) {
    if (amplitude <= 1e-6) {
        return -120.0;
    }
    return 20.0 * std::log10(amplitude);
}

inline std::string format_timecode_ms(double ms, bool always_sign = false) {
    const long long total_ms = std::llround(std::abs(ms));
    std::string sign;
    if (total_ms == 0) {
        sign = always_sign ? "+" : "";
    } else if (ms < 0.0) {
        sign = "-";
    } else if (always_sign) {
        sign = "+";
    }

    const long long millis = total_ms % 1000;
    const long long total_sec = total_ms / 1000;
    const long long secs = total_sec % 60;
    const long long total_min = total_sec / 60;
    const long long mins = total_min % 60;
    const long long hours = total_min / 60;

    char buf[64];
    if (hours > 0) {
        std::snprintf(buf, sizeof(buf), "%s%02lld:%02lld:%02lld.%03lld",
                      sign.c_str(), hours, mins, secs, millis);
    } else {
        std::snprintf(buf, sizeof(buf), "%s%02lld:%02lld.%03lld",
                      sign.c_str(), total_min, secs, millis);
    }
    return std::string(buf);
}

inline std::string format_seconds(double seconds, int precision = 3, bool always_sign = false) {
    std::ostringstream oss;
    if (always_sign && seconds >= 0.0) {
        oss << '+';
    }
    oss << std::fixed << std::setprecision(precision) << seconds << " s";
    return oss.str();
}

inline std::string format_ms(double ms, int precision = 3, bool always_sign = false) {
    std::ostringstream oss;
    if (always_sign && ms >= 0.0) {
        oss << '+';
    }
    oss << std::fixed << std::setprecision(precision) << ms << " ms";
    return oss.str();
}

}
