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
 * Declaracion del exportador de reportes de sincronizacion en formatos JSON y CSV.
 */

#pragma once

#include "types.hpp"

#include <filesystem>
#include <string>

namespace vaa {

class ReportWriter {
public:
    static bool write_json(const SyncReport& report,
                           const std::filesystem::path& output_path,
                           std::string& error_out);

    static bool write_csv(const SyncReport& report,
                          const std::filesystem::path& output_path,
                          std::string& error_out);
};

}
