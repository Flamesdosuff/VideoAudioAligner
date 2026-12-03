#pragma once

#include "types.hpp"

#include <vector>

namespace vaa {

// Computes exact timeline sync offsets for secondary videos relative to the primary video.
//
// Convention (Primary placed at 00:00.000 on the NLE timeline):
//   timeline_offset_ms = T_primary_ms - T_secondary_ms
//
// Example:
//   Primary starts at 12.450 s, Secondary starts at 15.100 s:
//     timeline_offset = 12.450 - 15.100 = -2.650 s (-2650.000 ms)
//     -> Trim 00:02.650 from the start of Secondary (In-point = 00:02.650) and place at 00:00.000,
//        OR place Secondary at -2.650 s relative to Primary.
//
//   Primary starts at 15.100 s, Secondary starts at 12.450 s:
//     timeline_offset = 15.100 - 12.450 = +2.650 s (+2650.000 ms)
//     -> Place Secondary at 00:02.650 on the timeline (no head trim required).
SyncEntry compute_sync_entry(const AudioStartResult& primary,
                             const AudioStartResult& secondary);

} // namespace vaa
