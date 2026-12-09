/*
 * Declaracion del calculador de sincronizacion que obtiene el offset en la linea de tiempo,
 * recorte inicial e instrucciones para alinear cada video secundario con el primario.
 */

#pragma once

#include "types.hpp"

#include <vector>

namespace vaa {

SyncEntry compute_sync_entry(const AudioStartResult& primary,
                             const AudioStartResult& secondary);

}
