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
 * Implementacion de menus de consola, lectura segura de opciones numericas y selector de .osp.
 */

#include "console_ui.hpp"
#include "openshot_common.hpp"

#include <cmath>
#include <iomanip>
#include <iostream>

namespace fs = std::filesystem;

namespace vaa::ui {

void print_separator(char ch, int width) {
    std::cout << std::string(static_cast<std::size_t>(width), ch) << "\n";
}

void print_banner() {
    print_separator('=');
    std::cout << " AVAOC (Alineador Video Audio y Otras Cosas)\n";
    std::cout << " Copyright (C) 2026 Diego Teren Lara Montero (Flamesdostuff) | GNU AGPLv3\n";
    print_separator('=');
}

std::string trim_whitespace(std::string s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

std::string prompt_startup_mode() {
    while (true) {
        std::cout << "\n Que deseas hacer?\n"
                  << "   [1] Alinear (inputsvideos/ -> tabla + reportes + OpenShot .osp)\n"
                  << "   [2] Ordenar (ordenar/ -> archivos en orden alfanumerico en OpenShot .osp)\n"
                  << "   [0] Salir\n\n"
                  << " Elige una opcion: " << std::flush;

        std::string line;
        if (!std::getline(std::cin, line)) {
            return "";
        }
        line = openshot::to_lower_ascii(trim_whitespace(line));
        if (line == "0" || line == "salir" || line == "exit") {
            return "";
        }
        if (line == "1" || line == "align" || line == "alinear") {
            return "align";
        }
        if (line == "2" || line == "ordenar" || line == "order" || line == "sort") {
            return "ordenar";
        }
        std::cout << " [AVISO] Opcion invalida. Ingresa 1, 2 o 0.\n";
    }
}

std::optional<fs::path> prompt_select_osp_project(const std::vector<fs::path>& projects,
                                                  const std::string& prompt_label) {
    while (true) {
        std::cout << "\n Proyectos .osp encontrados:\n";
        for (std::size_t i = 0; i < projects.size(); ++i) {
            std::error_code ec;
            const auto bytes = fs::file_size(projects[i], ec);
            std::cout << "   [" << (i + 1) << "] " << openshot::path_to_utf8(projects[i].filename());
            if (!ec) {
                std::cout << "  (" << (bytes / 1024) << " KB)";
            }
            std::cout << "\n";
        }
        std::cout << "   [0] Salir\n\n";
        std::cout << " " << prompt_label << ": " << std::flush;

        std::string line;
        if (!std::getline(std::cin, line)) {
            return std::nullopt;
        }
        line = trim_whitespace(line);
        if (line.empty()) {
            continue;
        }

        int choice = -1;
        try {
            std::size_t idx = 0;
            choice = std::stoi(line, &idx);
            if (idx != line.size()) {
                choice = -1;
            }
        } catch (...) {
            choice = -1;
        }

        if (choice == 0) {
            return std::nullopt;
        }
        if (choice >= 1 && static_cast<std::size_t>(choice) <= projects.size()) {
            return projects[static_cast<std::size_t>(choice - 1)];
        }
        std::cout << " [AVISO] Opcion invalida. Ingresa un numero entre 0 y "
                  << projects.size() << ".\n";
    }
}

std::optional<double> prompt_positive_double(const std::string& label, double default_value) {
    while (true) {
        std::cout << " " << label << " [Enter = " << std::fixed << std::setprecision(1)
                  << default_value << "]: " << std::flush;
        std::string line;
        if (!std::getline(std::cin, line)) {
            return std::nullopt;
        }
        line = trim_whitespace(line);
        if (line.empty()) {
            return default_value;
        }
        try {
            std::size_t idx = 0;
            const double val = std::stod(line, &idx);
            if (idx == line.size() && std::isfinite(val) && val > 0.0) {
                return val;
            }
        } catch (...) {
        }
        std::cout << " [AVISO] Ingresa un numero mayor a 0 (ej. 5, 10, 2.5).\n";
    }
}

std::optional<std::int64_t> prompt_positive_int(const std::string& label,
                                                std::int64_t default_value) {
    while (true) {
        std::cout << " " << label << " [Enter = " << default_value << "]: " << std::flush;
        std::string line;
        if (!std::getline(std::cin, line)) {
            return std::nullopt;
        }
        line = trim_whitespace(line);
        if (line.empty()) {
            return default_value;
        }
        try {
            std::size_t idx = 0;
            const std::int64_t val = std::stoll(line, &idx);
            if (idx == line.size() && val > 0) {
                return val;
            }
        } catch (...) {
        }
        std::cout << " [AVISO] Ingresa un numero entero positivo (ej. 1, 2, 3, 4, 5).\n";
    }
}

bool prompt_yes_no(const std::string& label, bool default_yes) {
    std::cout << "\n " << label << (default_yes ? " [S/n]: " : " [s/N]: ") << std::flush;
    std::string line;
    if (!std::getline(std::cin, line)) {
        return false;
    }
    line = openshot::to_lower_ascii(trim_whitespace(line));
    if (line.empty()) {
        return default_yes;
    }
    return line == "s" || line == "si" || line == "y" || line == "yes";
}

}
