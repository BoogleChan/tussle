// Phillip's published policies (slippi-ai by Vlad Firoiu, MIT; vladfi/phillip-models on Hugging Face,
// MIT): the list of every model (index-v1.json, kept in the Phillip folder beside the game and
// refreshed from Hugging Face when asked), downloads checked against the index's SHA-256, and what a
// downloaded model says about itself (the players it can play like). The AI that plays them is
// phillip_ai.h; the launcher's AI pages show this.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace phillip_models {

struct Model {
  std::string name;                    // "fox_d18_vs_marth_v3" (the file is <name>.onnx)
  std::vector<int> characters;         // internal character ids it plays (libmelee's numbering)
  std::vector<int> opponents;          // internal ids it was trained against; empty: any
  int delay = 0;                       // frames between what it sees and what it presses
  std::string agent_type;              // "imitation", "rl", ...
  uint64_t size = 0;                   // bytes
  std::string sha256, url;             // url empty: it comes with the game (Mang0's, for any opponent)
  std::string pro;                     // one of Melee Unlocked's, for that preset ("mang0"); empty: Phillip's own
  // Not from the index:
  bool present = false;                // downloaded
  int download = 0;                    // 0 none, 1 waiting, 2 downloading, -1 the last attempt failed
  double progress = 0;                 // 0..1 while downloading
  std::string error;                   // why the last attempt failed
};

// The folder holding the index and the models: <game folder>/Phillip/ (MELEE_PHILLIP_DIR overrides).
std::string folder();

// Every model in the index, sorted by character, opponent and name, with its download state, then Melee Unlocked's
// (Model::pro), which only the presets use.
// Reads the saved index the first time (no network).
std::vector<Model> models();
// Changes whenever the list or a download's state changes (the menu redraws its rows on a change).
uint64_t generation();

// Fetches index-v1.json again in the background. refresh_state: 0 idle, 1 fetching, -1 the last
// fetch failed (refresh_error says why). The saved copy is replaced only by a good one.
void refresh();
int refresh_state();
std::string refresh_error();
std::string index_date();   // when the saved index was fetched ("2026-11-17"), empty when there is none

// Downloads one model in the background (one at a time, in the order asked), checked against the
// index's SHA-256 before it is used. first: before those waiting (what a preset wants now). cancel stops it (and any still waiting).
void download(const std::string& name, bool first = false);
void cancel(const std::string& name);
bool remove(const std::string& name);   // deletes a downloaded model's file

// A downloaded model's own description (the ONNX file's "slippi_ai" metadata, read without
// onnxruntime). names: the players it can play like, one name per code, the default first.
struct Info {
  bool ok = false;
  std::vector<std::string> names;
  std::string default_name;
  int delay = 0;
};
Info info(const std::string& name);

// What a port can be given besides one model (docs/phillip-on-the-select-2026-12-21.md, "Presets"): the model then
// follows the match. The settings keep the id.
struct Preset {
  enum Kind { Auto, Level, Basic, Pro } kind;
  const char* id;        // "*", "@master", "@basic", "@mang0"
  const char* name;      // "Master"
  int fighter = -1;      // a pro's: the internal id of the only fighter they play,
  int costume = 0;       // their costume,
  const char* like = ""; // and their name in the models' own lists of players
};
const std::vector<Preset>& presets();              // Auto first, the levels strongest first, Basic, the pros
const Preset* preset(const std::string& choice);   // nullptr: a model's name. Empty is Auto too

// The model `choice` (a preset, or a model's name) wants for `self` (internal character id) against `opponent` (-1 not
// known), downloaded or not; empty: there is none. Auto is Phillip's own rule from his Twitch bot (slippi-ai's
// eval_lib.py build_matchup_table): the self-play model for the matchup, else the fighter's ditto one, else any of its
// self-play ones, else its imitation one, all of one reaction time.
std::string wants(int self, int opponent, const std::string& choice);
// The model that plays now, from the downloaded ones: what `choice` wants, or while that isn't here the best of the
// others; a level has no other. Empty: none. check_files: a file deleted by hand counts as gone (reads the disk).
std::string choose(int self, int opponent, const std::string& choice, bool check_files = true);
std::string path_of(const std::string& name);
// The character a model or a pro's preset plays (the first, for a model that plays several): internal id, -1 none. With
// an empty name: the character of the first downloaded model.
int character_of(const std::string& name);

// "Fox", "Captain Falcon"... for an internal character id; "?" for none.
std::string character_name(int internal_id);
// "Fox vs Marth", "Falcon vs all" (short names), for the menu's rows.
std::string label(const Model& m);

}  // namespace phillip_models
