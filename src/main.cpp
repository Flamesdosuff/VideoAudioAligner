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
 * Punto de entrada principal: inicializa consola UTF-8, lee argumentos CLI,
 * pregunta que modo ejecutar (Alinear u Ordenar) y delega al modulo correspondiente.
 */

#include "cli_options.hpp"
#include "console_ui.hpp"
#include "mode_align.hpp"
#include "mode_ordenar.hpp"

#include <iostream>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif

    vaa::CliOptions opts;
    if (!vaa::parse_cli(argc, argv, opts)) {
        return 1;
    }
    if (opts.show_help) {
        vaa::print_help(argv[0]);
        return 0;
    }

    vaa::resolve_default_paths(opts);
    vaa::ui::print_banner();

    std::string chosen_mode = opts.mode;
    if (chosen_mode.empty()) {
        chosen_mode = vaa::ui::prompt_startup_mode();
        if (chosen_mode.empty()) {
            std::cout << " Saliendo de AVAOC.\n";
            return 0;
        }
        vaa::ui::print_separator('-');
    }

    if (chosen_mode == "ordenar") {
        return vaa::run_ordenar_mode(opts);
    }
    return vaa::run_align_mode(opts);
}
