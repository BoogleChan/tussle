// Preview scenes: the launcher, drawn over the running game, puts the game in a scene that shows what
// the row under its cursor does (Fountain of Dreams with Lagless FoD on or off...), then sends it back
// to the main menu when it closes. A preview is the game's own debug VS match (GM_DEBUG_VS, the
// attract-mode match start: no menus, untimed) run through the scene manager's override, with the
// stage and fighters set for the scene. Nothing is recorded and Phillip's AI does not play in it.
// Everything here runs on the simulation thread, between two game frames.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>

namespace preview {

void install();                        // after ppc::init_dispatch
// Puts the game in `scene` ("fod", or another the table in preview_scene.cpp knows; anything after a
// '|' only tells versions apart), starting it again when it is the same (a setting it shows changed).
// Unknown or empty: no change.
void request(const std::string& scene);
// Back to the main menu, when a preview scene was asked for since the last end().
void end();
// Called once a frame while a launcher can ask for scenes: keeps asking the game to leave the scene it
// is in until the preview (or the main menu after end) has started.
void tick();
bool active();                         // a preview scene was asked for and not ended
// False while the game is between scenes on the way to a preview (loading, black frames): the
// launcher keeps showing the picture it had.
bool picture_ready();
// The game is in a fight (a VS, sudden death or training scene; every mode fights in one) that is not
// a preview: the launcher pauses the game there instead of running over it.
bool game_in_fight();

}  // namespace preview
