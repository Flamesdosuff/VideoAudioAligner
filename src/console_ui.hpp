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
 * Declaracion de utilidades de interfaz de consola compartidas (banner, separadores,
 * menus interactivos y selector de proyectos OpenShot .osp).
 */

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace vaa::ui {

void print_separator(char ch = '=', int width = 78);
void print_banner();
std::string trim_whitespace(std::string s);

std::string prompt_startup_mode();

std::optional<std::filesystem::path> prompt_select_osp_project(
    const std::vector<std::filesystem::path>& projects,
    const std::string& prompt_label);

std::optional<double> prompt_positive_double(const std::string& label, double default_value);
std::optional<std::int64_t> prompt_positive_int(const std::string& label, std::int64_t default_value);
bool prompt_yes_no(const std::string& label, bool default_yes = true);

}
