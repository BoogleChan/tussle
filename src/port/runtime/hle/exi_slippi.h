// Slippi EXI device (slot B): the game-side Slippi codes talk to it with DMA writes (command
// buffers) and DMA reads (responses). Port of Dolphin's CEXISlippi, grown feature by feature.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace slippi {

void init();
void shutdown();
// EXI transfers on the Slippi channel.
void dma_write(uint32_t addr, uint32_t size);
void dma_read(uint32_t addr, uint32_t size);
void imm_write(uint32_t data, uint32_t size);
uint32_t imm_read(uint32_t size);
// Diagnostics.
uint32_t gct_load_address();
uint64_t commands_seen();
uint64_t replays_written();
const std::string& replay_directory();
const std::string& last_replay_path();   // the .slp most recently written (for the game report upload)
void clip_notice(int32_t frame);         // a clip was marked: "Saved 0:12" over the delay text, with Camera Mode's sound
bool recording();                        // a .slp is open and taking this game's events (Static Recomp)
// Widescreen 16:9 (Slippi's optional code, compiled in both ways). request_* is thread-safe and
// takes effect on the simulation thread at the next retrace; the initial value comes from the
// command line / settings before the game loads the code table.
void request_widescreen(bool on);
bool widescreen();
void request_fod_reflections(bool on);
void poll_options();
// Where the game loaded Slippi's code table, [*lo, *hi). False before the game has loaded it.
bool gct_range(uint32_t* lo, uint32_t* hi);
// A game file as Slippi serves it (Sys/GameFiles/GALE01: the file itself, or its .diff applied to the
// disc's copy, with its links to the disc resolved; or one rebuilt from the ISO at start). The Recomp
// gets these over this device; the Native engine's host puts them in its disc file table. Empty when
// the Sys folder has none. Built once and kept (init() starts building them all at boot).
const std::vector<uint8_t>& game_file(const std::string& name);

}  // namespace slippi
