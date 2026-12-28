// The logging player's state log (--state-log <file>): at the end of every game frame of a replay
// (Slippi's frame bookend), the game's own state, for comparing the launcher's replay preview with
// the game frame by frame. Written by the playback build; read with game/tools/state_log.py.
//
// What each frame holds (guest bytes as they are in RAM, big-endian):
//   - the static data: .bss, .sdata and .sbss (the match camera, the player slots, the stage info,
//     the HUD, the random seed, the screen flash and every other global; the sound buffers and two
//     big per-frame buffers are left out, as zeros: kNoise in state_log.cpp);
//   - every GObj: its header, the start of its user data (a fighter's whole Fighter struct), and for
//     a GObj with a joint tree, every joint (flags, rotation/scale/translation, world matrix);
//   - every camera GObj's CObj and the eye/interest objects it points at;
//   - every particle, generator and the AppSRTs they use;
//   - the camera's subjects (CmSubject: each one's place and box, as the camera frames them).
// Each block is stored as the bytes that changed since the frame before (the first time: all of it),
// so a block that keeps its key and size from frame to frame costs little.
//
// File layout (the log's own numbers little-endian):
//   "MLSTATE1"  u32 header_bytes  header text (key=value lines)
//   records: 'F' i32 frame | 'B' u8 kind u32 key u32 aux u32 size {u32 offset u32 length bytes}* u32 0xFFFFFFFF
//            | 'E' (end of frame) | 'X' (end of file)
// A block missing from a frame is gone (the object was freed).
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace slippi::state_log {
enum Kind : uint8_t {
  kStatic = 1,      // key: section start address
  kGObj = 2,        // key: GObj address; aux: classifier | p_link << 16 | obj_kind << 24
  kUserData = 3,    // key: GObj address; aux: user data address
  kJoints = 4,      // key: GObj address; aux: root JObj; per joint: u32 jobj, u32 flags, 0x28 SRT, 0x30 matrix
  kParticle = 5,    // key: particle address; aux: link (0..15)
  kGenerator = 6,   // key: generator address
  kAppSrt = 7,      // key: AppSRT address
  kCObj = 8,        // key: CObj address; aux: GObj address
  kWObj = 9,        // key: WObj address; aux: CObj address
  kSubject = 10,    // key: CmSubject address (the camera's subjects: fighters, some items); 0x6C bytes
};

bool open(const std::string& path, const std::string& replay);   // --state-log; false when it cannot be written
bool enabled();
void frame(int32_t frame);   // at a frame bookend: the state at the end of that frame
void close();                // at the game's end and at exit (also flushes)
}  // namespace slippi::state_log
