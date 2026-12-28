// See event_clip_files.h. SPDX-License-Identifier: GPL-2.0-or-later
#include "event_clip_files.h"
#include <cstring>

namespace source_port {
namespace {
#include "event_clip_data.h"   // generated (tools/event_clips/embed_clips.py)
}  // namespace

const ClipFile* event_clip_file(const char* name) {
  for (const ClipFile& c : kClips) if (name && std::strcmp(c.name, name) == 0) return &c;
  return nullptr;
}
}  // namespace source_port
