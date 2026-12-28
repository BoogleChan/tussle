// Cosmetics > Audio: the game's own songs by number, and each versus stage's main and alternate song.
// Made by tools/stage_music.py from the disc's stage files (their StageParam rows; the row whose StKind is the stage's
// own number) and the decomp's song table (lb/lbaudio_ax.static.h, hps_files). Numbers, no disc data.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace cosmetics_audio {

inline constexpr int kGameSongs = 99;
inline constexpr const char* kGameSongFiles[kGameSongs] = {
    "1p_qk.hps", "akaneia.hps", "baloon.hps", "bigblue.hps", "castle.hps", "continue.hps",
    "corneria.hps", "docmari.hps", "ending.hps", "famidemo.hps", "ff_1p01.hps", "ff_1p02.hps",
    "ff_bad.hps", "ff_dk.hps", "ff_emb.hps", "ff_flat.hps", "ff_fox.hps", "ff_fzero.hps",
    "ff_good.hps", "ff_ice.hps", "ff_kirby.hps", "ff_link.hps", "ff_mario.hps", "ff_nes.hps",
    "ff_poke.hps", "ff_samus.hps", "ff_step1.hps", "ff_step2.hps", "ff_step3.hps", "ff_yoshi.hps",
    "flatzone.hps", "fourside.hps", "gameover.hps", "garden.hps", "greatbay.hps", "greens.hps",
    "howto.hps", "howto_s.hps", "hyaku.hps", "hyaku2.hps", "icemt.hps", "inis1_01.hps",
    "inis1_02.hps", "inis2_01.hps", "inis2_02.hps", "intro_es.hps", "intro_nm.hps", "item_h.hps",
    "item_s.hps", "izumi.hps", "kongo.hps", "kraid.hps", "menu01.hps", "menu02.hps",
    "menu3.hps", "mrider.hps", "mutecity.hps", "old_dk.hps", "old_kb.hps", "old_ys.hps",
    "onetto.hps", "onetto2.hps", "opening.hps", "pokesta.hps", "pstadium.hps", "pura.hps",
    "rcruise.hps", "s_info1.hps", "s_info2.hps", "s_info3.hps", "s_new1.hps", "s_new2.hps",
    "s_newcom.hps", "s_select.hps", "saria.hps", "shrine.hps", "siren.hps", "smari3.hps",
    "sp_end.hps", "sp_giga.hps", "sp_metal.hps", "sp_zako.hps", "swm_15min.hps", "target.hps",
    "venom.hps", "vl_battle.hps", "vl_castle.hps", "vl_corneria.hps", "vl_cosmos.hps", "vl_figure1.hps",
    "vl_figure2.hps", "vl_fzero.hps", "vl_last_v2.hps", "vs_hyou1.hps", "vs_hyou2.hps", "yorster.hps",
    "ystory.hps", "zebes.hps", "testnz.hps",
};
inline const char* game_song_file(int song) { return song >= 0 && song < kGameSongs ? kGameSongFiles[song] : nullptr; }

// A versus stage (the game's external number, Slippi's): its main song and its alternate one (-1: it has none).
struct StageSongs { int stage, main, alternate; };
inline constexpr StageSongs kStageSongs[] = {
    {2, 49, -1}, {3, 64, 63}, {4, 4, -1}, {5, 33, -1}, {6, 97, -1},
    {7, 6, -1}, {8, 96, -1}, {9, 60, 61}, {10, 56, -1}, {11, 66, -1},
    {12, 50, -1}, {13, 34, 74}, {14, 75, 1}, {15, 51, -1}, {16, 95, 77},
    {17, 35, -1}, {18, 31, -1}, {19, 41, 7}, {20, 43, 7}, {22, 84, -1},
    {23, 65, -1}, {24, 3, 55}, {25, 40, 2}, {27, 30, -1}, {28, 58, -1},
    {29, 59, -1}, {30, 57, -1}, {31, 81, 38}, {32, 78, 39},
};
inline const StageSongs* stage_songs(int stage) {
  for (const StageSongs& s : kStageSongs) if (s.stage == stage) return &s;
  return nullptr;
}

}  // namespace cosmetics_audio
