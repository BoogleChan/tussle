// Cosmetics, module match: skins in a match, on both engines (docs/cosmetics-2026-12-22.md).
//
// The engine says when it has loaded one of the disc's files for a match (a costume, a fighter's own data, a stage),
// before anything of it is drawn; the skin's colours are written over the file's own bytes then. Never during play.
// The bytes are made beforehand on a thread of their own (prepare), so a load only copies them. Only colours are
// written: no other game notices, whatever skins its player sees.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "pictures.h"
#include "skin.h"

namespace cosmetics::match {

// A file as the game has it in memory. `data` is its data block (HSD_Archive::data), its 0x20-byte header just before
// it; or the archive's first public address, when that is what the engine knows (`from_root`).
struct Loaded {
  std::string name;                   // "PlFxNr.dat"; the ending may be the other language's
  uint8_t* data = nullptr;
  bool from_root = false;
  int port = -1;                      // whose fighter (0-5); a stage: none
  int kind = -1, costume = 0;         // the fighter's internal kind and costume (an added one's: the vanilla one it is made on)
  int slot = 0;                       // the added costume they wear (Skin::slot), 0: a vanilla one
};

// Whose skins a port's fighter wears here.
struct Wearer {
  enum Who { Mine, Other, Nobody } who = Mine;
  std::string player;                 // Other: the key of put_player
};

struct Hooks {
  std::function<bool(const char* name, std::vector<uint8_t>& out)> disc_file;   // any thread
  std::function<Wearer(int port)> wearer;                                        // -1: the stage's
  std::function<void(uint8_t* at, uint32_t bytes)> wrote;                        // the Recomp's renderer has to know
  std::function<void(const std::string&)> log;
};
void set_hooks(Hooks h);

// Who draws a fighter's portrait from its model, posed as its vanilla portrait (portrait_pose.h): the launcher's portrait
// studio, which the program gives here (app/main.cpp). `disc_file` hands it the disc's files with a skin's colours
// already in them. Called on the worker's thread. None given: a skin's portrait is the disc's, painted.
using PortraitMaker = std::function<Bitmap(const std::function<bool(const char* name, std::vector<uint8_t>& out)>& disc_file, int subject, int costume)>;
void set_portrait_maker(PortraitMaker maker);

// Another player's skins, as they came from the lobby (already checked: skin.h from_json). An empty list: none.
void put_player(const std::string& player, std::vector<Skin> skins);
void clear_players();

void prepare();                       // the player's skins in use changed, or may have: makes the bytes in the background
void wait();                          // until that is done (the test)

// A match (or any scene with a stage) begins: forgets who wore what in the last one. Also where the stage's skin goes on.
void stage(const Loaded& file);
// A file the stage reads beside its own, in the middle of a match (Pokemon Stadium's transformations): whole in memory,
// `data` its data block. The stage's skin's colours for it go on; who wears what stays as it is.
void stage_part(const Loaded& file);
// A fighter is made: their costume's file, then their own data's (its articles). Two ports on one costume share its
// file, so they share a skin: this player's own comes first, then the lowest port's.
// An added costume has a file of its own (costume_copy), so only the second is its business.
void fighter(const Loaded& costume, const Loaded& data);

// The same for a file not of the game's: the whole file as the disc has it, for a model drawn elsewhere (the small window
// solo practice has). `stage`: a stage's; else a fighter's costume or own data, `kind`, `costume` and `slot` as Loaded's.
void paint(const std::string& name, std::vector<uint8_t>& bytes, bool stage, int kind, int costume, int slot, int subject, const Wearer& who);

// Whether paint would change that file at all: a look at the skins, nothing is read. Any thread.
bool paints(const std::string& name, int costume, int slot, int subject, const Wearer& who);

// ---- costumes the players added (Skin::slot), after a fighter's vanilla ones: costume number vanilla + slot - 1.
// A game that hasn't the skin plays and shows neutral instead, as Slippi does with any costume number it doesn't know.
// `who`: whose they are. `subject`: Skin::subject; two in one (Zelda and Sheik, the Ice Climbers) share their numbers.
uint32_t slots(int subject, const Wearer& who);            // a bit each: slot 1 is bit 0
int base_costume(int subject, int slot, const Wearer& who);   // the vanilla costume it is made on; -1: no such skin
// The whole file of an added costume, recoloured. `online`: with neutral's skeleton, which is what the others' games
// play with. Empty when it can't be made.
std::vector<uint8_t> costume_copy(int subject, int slot, const Wearer& who, bool online);
// The whole effect file that fighters share (skin.h's effect_file: Fox's and Falco's Reflector), with the colours of the
// skin this player wears on `costume` (or its added `slot`): a copy of the file for that player alone, so two players'
// can differ. Empty: the fighter has no such file, or the skin leaves it as the disc has it.
std::vector<uint8_t> effect_copy(int subject, int costume, int slot, const Wearer& who);

// A stage whose skin is made on a file from SSBM Nucleus (Skin::source): the whole file the game loads in the disc's
// place: the disc's stage, with the look of the parts the downloaded file can stand in for (file_check.h). `file`:
// the stage's ("GrNLa.dat"). Empty: no such skin, the file is not on this PC, or none of its parts can stand in; the
// game loads the disc's as ever.
// `online`: a match with others (file_check.h's StageRules): fewer of its parts may take the look.
std::vector<uint8_t> stage_copy(const std::string& file, const Wearer& who, bool online);

// ---- the stock icon and the select's portrait that go with what a player wears.
struct Drawn { uint64_t key = 0; int width = 0, height = 0; std::vector<uint8_t> texels; };   // direct_texels
// Null: the disc's own. `costume`: the vanilla one (an added one's base). Made at once when prepare() hasn't yet; but
// Sheik's portrait (19), which the disc hasn't got, on the thread of its own: null until it is there, so ask again.
std::shared_ptr<const Drawn> picture(Which w, int subject, int costume, int slot, const Wearer& who);

}  // namespace cosmetics::match
