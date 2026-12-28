// The recorded examples of Training CE's event menu, inside the program (event_clips/*.clip, made by tools/event_clips/).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>

namespace source_port {
struct ClipFile { const char* name; const uint8_t* bytes; size_t size; };
const ClipFile* event_clip_file(const char* name);   // null: there is none
}  // namespace source_port
