/* Options > Controllers' words: names, the line under each page, the details. SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <mu_native.h>
#include "mu_controllers.h"

int snprintf(char* dst, __SIZE_TYPE__ size, const char* format, ...);

int mc_kind(int ctl) { return ctl >> 2; }

const char* mc_name(int ctl)
{
    static const char* const is[MU_CTL_KINDS] = { "Nothing", "Keyboard", "Xbox controller", "PlayStation controller", "GameCube controller", "Switch controller", "Box controller" };
    return is[mc_kind(ctl)];
}

const char* mc_lamp(int ctl)
{
    static const char* const is[MU_CTL_KINDS] = { "NONE", "KEYBOARD", "XBOX PAD", "PS PAD", "GC PAD", "SWITCH", "BOX" };
    static char out[8][16];
    static int at;
    char* to;
    if (mc_kind(ctl) <= MU_CTL_KEYBOARD) {
        return is[mc_kind(ctl)];
    }
    to = out[at = (at + 1) % 8];
    snprintf(to, sizeof out[0], "%s %d", is[mc_kind(ctl)], (ctl & 3) + 1);
    return to;
}

const char* mc_label(int act)
{
    static const char* const is[MU_CTL_ACTIONS] = { "A", "B", "X", "Y", "Z", "START", "L click", "R click", "D-pad up", "D-pad down", "D-pad left", "D-pad right",
        "C up", "C down", "C left", "C right", "Stick up", "Stick down", "Stick left", "Stick right", "L light", "R light", "Mod X", "Mod Y", "Light", "Mid", "Modifier" };
    return act >= 0 && act < MU_CTL_ACTIONS ? is[act] : "";
}

void mc_spoken(int act, char* to)
{
    static const char* const is[MU_CTL_ACTIONS] = { "A", "B", "X", "Y", "Z", "START", "L, all the way", "R, all the way", "D-pad up", "D-pad down", "D-pad left", "D-pad right",
        "C-stick up", "C-stick down", "C-stick left", "C-stick right", "stick up", "stick down", "stick left", "stick right", "L, a light press", "R, a light press",
        "Mod X", "Mod Y", "light", "mid", "modifier" };
    strcpy(to, is[act]);
}

const char* mc_section(int sec)
{
    static const char* const is[S_COUNT] = { "See which controller plays as which port.", "Choose what each button does.", "Calibrate a PhobGCC and change its settings.",
        "Turn the Rumble feature on or off.", "Open the menu or mark a clip with buttons." };
    return is[sec];
}

static const struct { u16 bit; const char* say; } key_say[12] = {
    { 0x40, "L" }, { 0x20, "R" }, { 0x10, "Z" }, { 0x100, "A" }, { 0x200, "B" }, { 0x400, "X" }, { 0x800, "Y" }, { 0x1000, "START" },
    { 8, "D-pad up" }, { 4, "D-pad down" }, { 1, "D-pad left" }, { 2, "D-pad right" },
};
const char* mc_keys(int mask, char* to)
{
    int i;
    to[0] = 0;
    for (i = 0; i < 12; i++) {
        if (mask & key_say[i].bit) {
            if (to[0] != 0) {
                strcat(to, " + ");
            }
            strcat(to, key_say[i].say);
        }
    }
    return to;
}

const char* mc_side(int row)
{
    static const char* const acts[MU_CTL_ACTIONS] = { "A", "B", "X", "Y", "Z", "START", "L CLICK", "R CLICK", "D UP", "D DOWN", "D LEFT", "D RIGHT", "C UP", "C DOWN", "C LEFT", "C RIGHT",
        "UP", "DOWN", "LEFT", "RIGHT", "L LIGHT", "R LIGHT", "MOD X", "MOD Y", "LIGHT", "MID", "MODIFIER" };
    if (row >= R_ACT0 && row < R_ACT0 + MU_CTL_ACTIONS) {
        return acts[row - R_ACT0];
    }
    if (mc_ps_of(row) >= 0) {   /* its name, in the block letters */
        static char s[24];
        int i;
        snprintf(s, sizeof s, "%s", mc_ps_name(row));
        for (i = 0; s[i] != 0; i++) {
            s[i] = s[i] >= 'a' && s[i] <= 'z' ? (char) (s[i] - 32) : s[i];
        }
        return s;
    }
    if (row >= R_GOL && row <= R_GOM) {
        return row == R_GOL ? "L TRIGGER" : row == R_GOA ? "LEFT STICK" : row == R_GOR ? "R TRIGGER" : row == R_GOC ? "C STICK" : "MORE";
    }
    if (row < R_LOOSE0) {
        return "PORT";
    }
    if (row < R_BACK) {
        return "NOT IN USE";
    }
    switch (row) {
    case R_BACK: return "BACKGROUND";
    case R_LISTS: return "LIST";
    case R_SDEAD: case R_CDEAD: return "DEAD ZONE";
    case R_SRANGE: case R_CRANGE: return "RANGE";
    case R_SROUND: case R_CROUND: return "CALIBRATE";
    case R_PUSH: return "PUSH";
    case R_LSTART: case R_RSTART: return "STARTS AT";
    case R_LCLICK: case R_RCLICK: return "CLICKS AT";
    case R_LTOP: case R_RTOP: return "GOES UP TO";
    case R_LDEP: case R_RDEP: return "PRESSES";
    case R_LEVEL: return "PRESSED AT";
    case R_RESET: return "DEFAULTS";
    case R_ACAL: return "LEFT STICK";
    case R_CCAL: return "C STICK";
    case R_MENU: return "MENU";
    case R_CLIP: return "CLIP";
    case R_MENUKEYS: return "MENU BUTTONS";
    default: return "CLIP BUTTONS";
    }
}

static const char* act_says(int a)
{
    switch (a) {
    case MU_CTL_A: return "Attacks.";
    case MU_CTL_B: return "Special moves.";
    case MU_CTL_X: case MU_CTL_Y: return "Jumps.";
    case MU_CTL_Z: return "Grabs.";
    case MU_CTL_START: return "Pauses.";
    case MU_CTL_L: case MU_CTL_R: return "The trigger pressed all the way: shield, dodge, tech.";
    case MU_CTL_LA: case MU_CTL_RA: return "The trigger pressed part of the way: light shield.";
    case MU_CTL_DU: return "Taunts.";
    case MU_CTL_DD: case MU_CTL_DL: case MU_CTL_DR: return "The D-pad.";
    case MU_CTL_SU: case MU_CTL_SD: case MU_CTL_SL: case MU_CTL_SR: return "Pushes the stick all the way.";
    case MU_CTL_CU: case MU_CTL_CD: case MU_CTL_CL: case MU_CTL_CR: return "Pushes the C-stick all the way.";
    case MU_CTL_STICKMOD: return "Held: the stick goes only part of the way.";
    case MU_CTL_MODX: return "Held: walks, and aims flatter.";
    case MU_CTL_MODY: return "Held: walks slowly, and aims steeper.";
    case MU_CTL_LIGHT: return "A light shield.";
    default: return "A shield between light and full.";
    }
}

static int trigger_travels(int row)   /* of the light press, or of the click */
{
    const int left = row >= R_LSTART && row <= R_LDEP;
    return mc_travels(row == R_LCLICK ? MU_CTL_L : row == R_RCLICK ? MU_CTL_R : left ? MU_CTL_LA : MU_CTL_RA);
}

void mc_say(int row, char* to)
{
    const char* s = "";
    if (mc_ps_of(row) >= 0 || (row >= R_GOL && row <= R_GOM)) {
        mc_ps_say(row, to);
        return;
    }
    if (row < R_LOOSE0) {
        const int d = C.ports[row];
        if (d != 0) {
            snprintf(to, 96, mc_here(d) ? "%s in port %d." : "%s: not connected now.", mc_name(d), row + 1);
        } else {
            snprintf(to, 96, mc_next_port() == row ? "Press a button on a controller to take port %d." : "Port %d is free.", row + 1);
        }
        return;
    }
    if (row < R_BACK) {
        snprintf(to, 96, "%s: plays in no port.", mc_name(C.loose[row - R_LOOSE0]));
        return;
    }
    if (row >= R_ACT0 && row < R_ACT0 + MU_CTL_ACTIONS) {
        strcpy(to, act_says(row - R_ACT0));
        return;
    }
    switch (row) {
    case R_BACK: s = C.s.option[MU_CTL_BACKGROUND] ? "Controllers work from behind other windows." : "Controllers stop when you leave the window."; break;
    case R_LISTS: s = C.lists == PG_BUTTONS ? "Now: the buttons and the D-pad." : C.lists == PG_STICKS ? "Now: both sticks." : "Now: both triggers."; break;
    case R_SDEAD: s = "In this circle the control stick counts as let go."; break;
    case R_CDEAD: s = "In this circle the C-stick counts as let go."; break;
    case R_SRANGE: s = "How far the control stick goes when pushed all the way."; break;
    case R_CRANGE: s = "How far the C-stick goes when pushed all the way."; break;
    case R_SROUND: case R_CROUND: s = C.d.measured[row == R_CROUND] ? "Measured. A measures it again." : "Measures how far this stick really goes."; break;
    case R_PUSH: s = "How far the stick goes with the modifier held."; break;
    case R_LSTART: case R_RSTART: s = trigger_travels(row) ? "Before this, the trigger counts as let go." : "A button has no travel."; break;
    case R_LCLICK: case R_RCLICK: s = trigger_travels(row) ? "From here on it is pressed all the way." : "A button has no travel."; break;
    case R_LTOP: case R_RTOP: s = mc_value(row) < 100 ? "A light shield only: it never clicks." : "The light press goes all the way up."; break;
    case R_LDEP: case R_RDEP: s = "How deep this button presses the trigger."; break;
    case R_LEVEL:
        mc_spoken(C.row - R_ACT0, to);
        to[0] = to[0] >= 'a' && to[0] <= 'z' ? (char) (to[0] - 32) : to[0];
        strcat(to, ": pressed from here on.");
        return;
    case R_RESET: s = mc_pads() ? "Puts everything of this controller back." : "Puts every button of this controller back."; break;
    case R_ACAL: s = "Calibrates your Phob's left stick, all in one go."; break;
    case R_CCAL: s = "Calibrates your Phob's C-stick, all in one go."; break;
    case R_MENU: s = C.s.option[MU_CTL_MENU] ? "Opens the menu during a match. Not online." : "No buttons open the menu during a match."; break;
    case R_CLIP: s = C.s.option[MU_CTL_CLIP] ? "Marks a clip in the replay at that moment." : "No buttons mark a clip."; break;
    case R_MENUKEYS: s = "Pressed together, on any controller."; break;
    case R_CLIPKEYS: s = "Pressed in a match, on any controller."; break;
    default: break;
    }
    strcpy(to, s);
}

int mc_needs(const char** a, const char** b)
{
    *a = "A Phob is a GameCube controller.";
    *b = mc_kind(mc_dev()) != MU_CTL_GC ? "Press a button on yours first." : "Press A on the Phob itself.";
    return mc_kind(mc_dev()) != MU_CTL_GC || mc_kind(C.me) != MU_CTL_GC;
}

void mc_details(int row, char* kind, int* blue)   /* what sort of setting it is */
{
    *blue = row == R_LISTS || row == R_ACAL || row == R_CCAL || (row >= R_GOL && row <= R_GOM);
    if (mc_ps_of(row) >= 0 || (row >= R_GOL && row <= R_GOM)) {
        strcpy(kind, mc_ps_of(row) >= 0 ? "Kept in your Phob: the game changes nothing in it." : "Opens a page of its own.");
        return;
    }
    strcpy(kind, row == R_LISTS ? "Changes what this page shows." : row < R_LOOSE0 ? "Given out again each time the game starts." :
           *blue ? "Opens the calibration." : "Setting: changes at once, and is saved.");
}

void mc_about(int row, McAbout* a)
{
    static const char dead[] = "A circle around the middle. While the stick is in it, the game gets a stick that is let go. Outside it, nothing changes. For a stick that drifts, or does not come back to its middle.";
    static const char measure[] = "Measures this controller's stick. First its middle, let go. Then roll it around its edge until the ring is closed. After that, all the way is all the way in every direction, and the ring fits the game's eight corners.";
    memset(a, 0, sizeof *a);
    if (mc_ps_of(row) >= 0 || (row >= R_GOL && row <= R_GOM)) {
        mc_ps_about(row, a);
        return;
    }
#define ABOUT(...) do { static const McAbout is = { __VA_ARGS__ }; *a = is; return; } while (0)
    if (row >= R_ACT0 && row < R_ACT0 + MU_CTL_ACTIONS) {
        const int act = row - R_ACT0, keys = mc_kind(mc_dev()) == MU_CTL_KEYBOARD, way = act >= MU_CTL_CU && act <= MU_CTL_SR;
        static char said[96];
        switch (act) {
        case MU_CTL_L: case MU_CTL_R: a->what = "All the way down: a full shield, an air dodge, a tech, an L-cancel."; break;
        case MU_CTL_LA: case MU_CTL_RA: a->what = "The trigger's travel, before the click: a light shield. It can be on its own button."; break;
        case MU_CTL_MODX: a->what = "While it is held, the stick goes 0.6625 sideways, to walk, and a diagonal is flatter. With Mod Y, the C-stick's buttons are the D-pad."; break;
        case MU_CTL_MODY: a->what = "While it is held, the stick goes 0.3375 sideways, to walk slowly, and a diagonal is steeper. With Mod X, the C-stick's buttons are the D-pad."; break;
        case MU_CTL_LIGHT: a->what = "The lightest shield, 49 of 140."; break;
        case MU_CTL_MID: a->what = "A middle shield, 94 of 140."; break;
        default: snprintf(said, sizeof said, "%s In the game's own controls.", act_says(act)); a->what = said; break;
        }
        a->each[0] = keys ? "Press A, then press the key to use. It waits 8 seconds, then leaves things as they were." :
                     mc_pads() && way ? "Press A, then push a stick that way, or press a button. A button pushes it all the way." :
                     "Press A, then press the button to use. It waits 8 seconds, then leaves things as they were.";
        a->each[1] = "The controller ruleset: one button does one thing. If the button is used already, the two trade places.";
        a->each[2] = keys ? "The keys work as a box controller's buttons do with HayBox: of two opposite directions, the later one counts." :
                     mc_deep(row) ? "Z sets how deep the trigger or stick must go to count as pressed." : "A trigger on another job loses its light press.";
        return;
    }
    if (row < R_LOOSE0) {
        ABOUT("The controller that plays as this port. Press A to pick it up, carry it to another port with the stick, and press A to plug it in. If there is one there already, the two change places.",
              { NULL }, { "A GameCube controller takes the lowest free port when it is plugged in, before any other kind. Any other takes one when a button is pressed on it.",
              "All four taken: press a button on a controller not in use, then choose the port it replaces.",
              "Unplug one, and its port is free. During a match it keeps its port." });
    }
    switch (row) {
    case R_BACK: ABOUT("What controllers do when you click on another window while the game runs.", { "Off", "On" },
                       { "The game does not hear them until you go back to it.", "They keep working. For a second screen, or a chat beside the game." });
    case R_LISTS: ABOUT("This controller has a lot to set, so its page has three lists.", { "Buttons", "Sticks", "Triggers" },
                        { "What each button does, and the D-pad.", "Each direction of both sticks, the modifier, the dead zone, the range, and calibrating.",
                          "The light press and the click of each trigger, and where they begin." });
    case R_SDEAD: case R_CDEAD: ABOUT(dead, { NULL }, { "The game leaves out small pushes itself: under 0.2875 each way it does nothing. So most sticks need no dead zone here." });
    case R_SRANGE: case R_CRANGE: ABOUT("How far the stick goes for the game when it is pushed all the way. The whole stick gets smaller with it, not only its edge. For a stick that is at its edge too early.",
                                        { NULL }, { "Calibrating is better for most sticks: it fits every direction by itself." });
    case R_PUSH: ABOUT("How far the stick goes while the modifier is held, of a full push. To walk with a stick that is a button or a key.", { NULL },
                       { "It needs a button for the modifier, to the left of it." });
    case R_SROUND: case R_CROUND: ABOUT(measure, { NULL }, { "Our game does this, not the controller: it is saved here, for this controller only. Reset takes it away again.",
                                                             "A Phob calibrates itself, on its own page." });
    case R_LSTART: case R_RSTART: ABOUT("How far the trigger must go before it counts at all. For a trigger that is never quite let go.", { NULL },
                                        { "The game's light shield begins at 43 of 140 by itself, about a sixth of the way." });
    case R_LCLICK: case R_RCLICK: ABOUT("How far the trigger must go to be pressed all the way: a full shield, an air dodge, a tech. A GameCube trigger does it at the end, with a click. Most others have no click, so this is the place.",
                                        { NULL }, { "Lower: a short press is enough. Higher: more room for a light shield." });
    case R_LTOP: case R_RTOP: ABOUT("The most the light press gives, however far the trigger goes.", { NULL },
                                    { "Under 100%: it is a light shield only, and it does not press all the way. Put the click on another button then." });
    case R_LDEP: case R_RDEP: ABOUT("A button goes on or off, so it presses the trigger to one place. This is that place.", { NULL }, { "39% is 100 of 140, a light shield." });
    case R_RESET: ABOUT("Puts every button of this controller back as it was at first. It asks before it does.", { NULL },
                        { "This controller: the one that pressed a button last. Press a button on another one, and the page is about that one." });
    case R_ACAL: case R_CCAL:
        ABOUT("Calibrates a real PhobGCC. The Phob does it itself and saves it in its own memory, and this page guides you: how to wake it, turn its safe mode off and start, then which way to push. It measures the stick's middle and each notch in turn, 16 times: let go and press A, push and press A. Then you turn each corner, and each added notch, to where you want it.",
              { NULL }, { "All in one go: it saves only after the last notch.", "No notch cut there: let go and press A. Calibrating never adds or takes away a notch." });
    case R_MENU: ABOUT("Opens the settings menu while a match runs, when its buttons are pressed together on any controller. It does not open in an online match.", { "Off", "On" },
                       { "Nothing opens the menu during a match.", "The buttons above it open it." });
    case R_CLIP: ABOUT("Marks this moment in the match's replay when its buttons are let go, so you can find it later.", { "Off", "On" },
                       { "Nothing marks a clip.", "The buttons above it mark one." });
    case R_MENUKEYS: ABOUT("The buttons that open the menu. Press A, hold the new ones together, then let go.", { NULL },
                           { "One button that the game uses is not enough: it would open the menu all the time. One D-pad direction is fine." });
    case R_CLIPKEYS: ABOUT("The buttons that mark a clip. Press A, hold the new ones together, then let go.", { NULL }, { "One button is fine here." });
    default: a->what = ""; break;
    }
}
