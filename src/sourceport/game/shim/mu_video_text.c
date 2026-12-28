/* Options > Video's settings: their names, what each choice is called and does, and the page that explains it (X)
 * (docs/video-menu-mockup-2026-12-23.md). SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <stdlib.h>
#include "mu_video.h"

/* The last five numbers: all the room its object ever takes at size 1 (width, height, middle), measured over every value and
 * movement, and half its lamp with its longest word. */
const VmRow vm_row[MU_VIDEO_SETTINGS] = {
    [MU_VIDEO_OUTPUT] = { SCREEN, 3, "OUTPUT", { "MONITOR", "CRT", "MISTER" }, 0, 0, 0, 0, -1, 6.9213f, 5.5979f, -0.9152f, 0.0918f, 3.4875f },
    [MU_VIDEO_MISTER] = { SCREEN, 2, "MISTER", { "AUTOMATIC", NULL }, 0, 0, 0, 0, 1, 5.2472f, 5.2221f, -1.1394f, 0.0956f, 3.4875f },
    [MU_VIDEO_LZ4] = { SCREEN, 2, "COMPRESSION", { "OFF", "LZ4" }, 0, 0, 0, 0, 1, 5.4124f, 6.3539f, 0.0f, 0.1594f, 2.8884f },
    [MU_VIDEO_LINES] = { SCREEN, 2, "SCAN MODE", { "480I", "240P" }, 0, 0, 0, 0, 1, 6.8773f, 5.499f, 0.6306f, 0.0f, 3.4875f },
    [MU_VIDEO_TVTYPE] = { SCREEN, 3, "TV TYPE", { "GENERIC", "ARCADE", "NTSC" }, 0, 0, 0, 0, 1, 4.8278f, 5.1716f, -0.078f, 0.0851f, 3.4875f },
    [MU_VIDEO_CLOCK] = { SCREEN, 2, "PIXEL CLOCK", { "2560", "640" }, 0, 0, 0, 0, 1, 6.4091f, 4.684f, 0.1246f, 0.3309f, 3.4875f },
    [MU_VIDEO_DISPLAY] = { SCREEN, 3, "DISPLAY", { "WINDOW", "BORDERLESS", "EXCLUSIVE" }, 0, 0, 0, 0, 1, 6.8386f, 5.116f, 0.3335f, -0.1116f, 3.4875f },
    [MU_VIDEO_WINDOW] = { SCREEN, 6, "WINDOW", { NULL }, 0, 0, 0, 0, 1, 5.752f, 4.9078f, 0.0855f, -0.0953f, 3.4875f },
    [MU_VIDEO_SYNC] = { SYNC, 4, "SYNC", { "OFF", "V-SYNC", "VRR", "FRAME DELAY" }, 0, 0, 0, 0, 1, 6.8444f, 7.2745f, 0.0292f, -1.3557f, 3.4875f },
    [MU_VIDEO_VRRDELAY] = { SYNC, 2, "VRR DELAY", { "OFF", "ON" }, 0, 0, 0, 0, 1, 4.3418f, 5.3209f, 0.0185f, 0.3588f, 2.8264f },
    [MU_VIDEO_FLIP] = { SYNC, 0, "FLIP TIMING", { NULL }, -20, 10, 1, 1, 1, 4.297f, 5.4645f, -0.0063f, 0.1738f, 3.4875f },
    [MU_VIDEO_REFLEX] = { SYNC, 3, "REFLEX", { "OFF", "ON", "BOOST" }, 0, 0, 0, 0, 1, 6.6805f, 5.48f, 0.1861f, 0.4045f, 3.4875f },
    [MU_VIDEO_TOP] = { SYNC, 0, "TOP LINES", { NULL }, 0, 20, 1, 0, -1, 5.733f, 4.8906f, 0.0f, 0.1053f, 2.0855f },
    [MU_VIDEO_BOTTOM] = { SYNC, 0, "BOTTOM LINES", { NULL }, 0, 20, 1, 0, 1, 5.733f, 4.8906f, 0.0f, -0.1053f, 2.0855f },
    [MU_VIDEO_WAIT] = { SYNC, 0, "FLIP WAIT", { NULL }, 0, 12, 1, 0, -1, 5.6387f, 5.4098f, 0.0f, -0.0974f, 3.4875f },
    [MU_VIDEO_BUDGET] = { SYNC, 4, "FRAME BUDGET", { "95%", "98%", "99%", "99.5%" }, 0, 0, 0, 0, 1, 7.0196f, 4.4724f, 0.0f, -0.2208f, 3.4875f },
    [MU_VIDEO_ROOM] = { SYNC, 4, "ROLLBACK", { "NONE", "2 FRAMES", "4 FRAMES", "FULL" }, 0, 0, 0, 0, 1, 4.9719f, 5.2751f, 0.0f, 0.0f, 3.4875f },
    [MU_VIDEO_TEAR] = { SYNC, 1, "TEAR TEST", { "PLAY" }, 0, 0, 0, 0, 1, 4.8962f, 5.3501f, 0.0198f, 0.1151f, 3.4875f },
    [MU_VIDEO_LOAD] = { SYNC, 6, "LOAD", { "OFF", "2 MS", "4 MS", "6 MS", "8 MS", "12 MS" }, 0, 0, 0, 0, 1, 5.5495f, 5.6099f, 0.0f, -0.3775f, 3.4875f },
    [MU_VIDEO_ASPECT] = { SHAPE, 5, "ASPECT", { "AUTO", "73:60", "4:3", "16:9", "STRETCH" }, 0, 0, 0, 0, 1, 8.2412f, 3.5685f, 0.0f, 0.0f, 3.4875f },
    [MU_VIDEO_WIDTH] = { SHAPE, 0, "WIDTH", { NULL }, 80, 120, 2, 0, 1, 7.5816f, 3.6855f, 0.0f, -0.3218f, 3.4875f },
    [MU_VIDEO_WIDE] = { SHAPE, 2, "WIDESCREEN", { "OFF", "ON" }, 0, 0, 0, 0, 1, 6.4752f, 4.9784f, 0.0f, 0.1155f, 2.8264f },
    [MU_VIDEO_HPOS] = { SHAPE, 0, "H POSITION", { NULL }, -40, 40, 1, 1, 1, 7.1319f, 3.8295f, 0.0f, 0.0f, 2.8109f },
    [MU_VIDEO_VPOS] = { SHAPE, 0, "V POSITION", { NULL }, -20, 20, 1, 1, -1, 3.276f, 7.2244f, 0.0f, 0.0f, 2.8109f },
    [MU_VIDEO_RESOLUTION] = { PICTURE, 7, "RESOLUTION", { "AUTO", "1X", "2X", "3X", "4X", "5X", "6X" }, 0, 0, 0, 0, 1, 6.0916f, 6.4303f, 0.0995f, 0.363f, 3.4875f },
    [MU_VIDEO_AA] = { PICTURE, 4, "ANTIALIASING", { "OFF", "2X", "4X", "8X" }, 0, 0, 0, 0, 1, 5.1413f, 5.0353f, 0.0f, 0.2293f, 2.8264f },
    [MU_VIDEO_TEXTURES] = { PICTURE, 5, "TEXTURES", { "1X", "2X", "4X", "8X", "16X" }, 0, 0, 0, 0, 1, 5.279f, 4.1902f, 0.0f, 0.15f, 2.7179f },
    [MU_VIDEO_SHADERS] = { PICTURE, 3, "SHADERS", { "ORIGINAL", "UBER", "HYBRID" }, 0, 0, 0, 0, 1, 5.126f, 5.4204f, 0.0f, -0.191f, 3.4875f },
    [MU_VIDEO_RENDERER] = { PICTURE, 3, "RENDERER", { "VULKAN", "D3D 12", "D3D 11" }, 0, 0, 0, 0, 1, 5.2814f, 4.7186f, 0.0f, 0.0f, 3.4875f },
    [MU_VIDEO_DEFLICKER] = { PICTURE, 2, "DEFLICKER", { "OFF", "ON" }, 0, 0, 0, 0, 1, 6.8703f, 5.5174f, 0.0303f, -0.0001f, 2.8264f },
    [MU_VIDEO_BEAM] = { MOTION, 2, "CRT BEAM", { "OFF", "ON" }, 0, 0, 0, 0, 1, 5.1844f, 4.6858f, -0.2662f, -0.1325f, 2.8264f },
    [MU_VIDEO_BRIGHT] = { MOTION, 0, "BRIGHTNESS", { NULL }, 10, 100, 5, 0, 1, 5.8048f, 5.8023f, 0.0f, 0.15f, 3.4875f },
    [MU_VIDEO_GAMMA] = { MOTION, 0, "GAMMA", { NULL }, 18, 28, 1, 0, 1, 5.9562f, 5.3054f, 0.0f, 0.0352f, 2.4389f },
    [MU_VIDEO_SCAN] = { MOTION, 5, "SCAN", { "OFF", "DOWN", "UP", "RIGHT", "LEFT" }, 0, 0, 0, 0, 1, 5.265f, 5.265f, 0.0f, 0.0f, 3.4875f },
    [MU_VIDEO_START] = { MOTION, 0, "SCAN START", { NULL }, 0, 95, 5, 0, 1, 4.6241f, 3.9444f, 0.0f, 0.1396f, 3.2759f },
    [MU_VIDEO_LCD] = { MOTION, 2, "PROTECTION", { "OFF", "ON" }, 0, 0, 0, 0, 1, 5.7632f, 5.1335f, 0.819f, -0.3754f, 2.8264f },
    [MU_VIDEO_TIMING] = { MOTION, 2, "BEAM TIMING", { "STEADY", "STRETCH" }, 0, 0, 0, 0, 1, 4.0523f, 5.576f, -0.1193f, 0.2068f, 3.4875f },
};

static const char* const says[MU_VIDEO_SETTINGS][5] = {   /* one for each choice, or one */
    [MU_VIDEO_OUTPUT] = { "The game on your PC's display.", "A real CRT on this PC.", "A CRT on a MiSTer." },
    [MU_VIDEO_MISTER] = { "A looks for a MiSTer. Automatic finds one.", "Always this one. A: any that is found." },
    [MU_VIDEO_LZ4] = { "Lowest latency, on a wired network.", "For a slow network." },
    [MU_VIDEO_LINES] = { "The game's own picture.", "Every other line." },
    [MU_VIDEO_TVTYPE] = { "Fits most televisions.", "For 15 kHz arcade monitors.", "Strict NTSC timing." },
    [MU_VIDEO_CLOCK] = { "Closest to 59.94 Hz.", "For a driver without 2560." },
    [MU_VIDEO_DISPLAY] = { "Play in a window.", "Fill the screen, as a window.", "Take over the whole screen." },
    [MU_VIDEO_WINDOW] = { "Set the window's size." },
    [MU_VIDEO_SYNC] = { "The picture may tear.", "No tearing.", "For G-Sync and FreeSync displays.", "No tearing, lowest latency." },
    [MU_VIDEO_VRRDELAY] = { "The game starts right after each flip.", "The game starts late, just in time." },
    [MU_VIDEO_FLIP] = { "Tear at the top: go lower. Bottom: higher." },
    [MU_VIDEO_REFLEX] = { "For NVIDIA cards.", "Lower latency on NVIDIA cards.", "Also keeps the card at full speed." },
    [MU_VIDEO_TOP] = { "Lines at the top your TV hides." },
    [MU_VIDEO_BOTTOM] = { "Lines at the bottom your TV hides." },
    [MU_VIDEO_WAIT] = { "Raise it if the very bottom tears." },
    [MU_VIDEO_BUDGET] = { "Higher: fewer tears, more latency." },
    [MU_VIDEO_ROOM] = { "Online: time kept for rollbacks." },
    [MU_VIDEO_TEAR] = { "Fills the screen, to tune by eye." },
    [MU_VIDEO_LOAD] = { "Slows one frame a second, to see where it lands.", "One frame a second is this much late." },
    [MU_VIDEO_ASPECT] = { "Follows the Widescreen setting.", "The shape Melee was made for.", "An old television's shape.", "A wide screen's shape.", "Fills the window." },
    [MU_VIDEO_WIDTH] = { "How wide the picture is on the TV." },
    [MU_VIDEO_WIDE] = { "See more at the sides of the stage." },
    [MU_VIDEO_HPOS] = { "Moves the picture left or right." },
    [MU_VIDEO_VPOS] = { "Moves the picture up or down." },
    [MU_VIDEO_RESOLUTION] = { "Fits the window.", "The GameCube's own.", "More pixels, for a faster PC." },
    [MU_VIDEO_AA] = { "Smooths jagged edges." },
    [MU_VIDEO_TEXTURES] = { "Keeps slanted surfaces sharp." },
    [MU_VIDEO_SHADERS] = { "New things can show a moment late.", "For a strong graphics card.", "New things are drawn right away." },
    [MU_VIDEO_RENDERER] = { "Choose what draws the game." },
    [MU_VIDEO_DEFLICKER] = { "Sharper and harder.", "Smoother and softer." },
    [MU_VIDEO_BEAM] = { "Clearer motion, from 120 Hz up." },
    [MU_VIDEO_BRIGHT] = { "Brighter, or clearer motion." },
    [MU_VIDEO_GAMMA] = { "Match your display's gamma." },
    [MU_VIDEO_SCAN] = { "The way the beam moves." },
    [MU_VIDEO_START] = { "Where the beam starts." },
    [MU_VIDEO_LCD] = { "Protects LCDs from ghost images." },
    [MU_VIDEO_TIMING] = { "Every frame's scan is the same length.", "Less delay online, now and then uneven." },
};

const char* const vm_section_says[SECTIONS] = {
    "Choose and set up the display.", "Tearing, latency and timing.", "The picture's shape and place.", "How sharp and smooth it looks.",
    "Clearer motion on flat panels.",
};

const VmAbout vm_about[MU_VIDEO_SETTINGS] = {
    [MU_VIDEO_OUTPUT] = {
        "Where the game is shown.",
        { "Monitor", "CRT", "MiSTer" },
        { "A normal PC display.",
          "A CRT on this PC's AMD card, with CRT Emudriver. It must be Windows' main display.",
          "Sent over the network to a MiSTer with the Groovy core, which drives the CRT." },
        "the picture as that display gets it.", NULL },
    [MU_VIDEO_MISTER] = {
        "Which MiSTer gets the picture. A looks for one on the network, and picks the next when there are several.",
        { "Automatic", NULL },
        { "Finds one each time the game starts.",
          "Always this one." },
        "the address, and how long a picture takes to send.", NULL },
    [MU_VIDEO_LZ4] = {
        "Packs each picture before it is sent to the MiSTer.",
        { "Off", "LZ4" },
        { "Sent as it is. The lowest latency on a wired gigabit network.",
          "Sends much less, for a slow network. Packing takes a little time." },
        "how long a picture takes to send.", NULL },
    [MU_VIDEO_LINES] = {
        "How the CRT draws the picture's lines.",
        { "480i", "240p" },
        { "All of the game's lines, in two halves that take turns. The game's own picture.",
          "Every other line is left out. Steadier, with dark gaps, as many players prefer." },
        "the lines on your own TV.", NULL },
    [MU_VIDEO_TVTYPE] = {
        "The timing sent to the TV. If the picture rolls or is off to one side, try another.",
        { "Generic", "Arcade", "NTSC" },
        { "Suits most televisions.",
          "For 15 kHz arcade monitors.",
          "The exact broadcast standard." },
        "the mode the TV runs in now.", NULL },
    [MU_VIDEO_CLOCK] = {
        "How wide the picture is when it leaves the PC. It looks the same on the TV.",
        { "2560", "640" },
        { "Lands the refresh rate closest to the game's 59.94 Hz.",
          "For a graphics driver that cannot do 2560." },
        "the mode the TV runs in now.", NULL },
    [MU_VIDEO_DISPLAY] = {
        "How the game sits on the PC's screen.",
        { "Window", "Borderless", "Exclusive" },
        { "In a window of the size you choose.",
          "Fills the screen, and other windows can still open over it.",
          "The game has the screen to itself." },
        "the picture, and the size it is really shown at.", NULL },
    [MU_VIDEO_WINDOW] = {
        "The size of the game's window. The sizes follow Aspect, so the window has no black bars.",
        { NULL },
        { "It only matters when Display is on Window." },
        "the window at its real size.", NULL },
    [MU_VIDEO_SYNC] = {
        "How finished frames reach the screen. A tear is a frame that changes while it is being drawn.",
        { "Off", "V-Sync", "VRR", "Frame Delay" },
        { "Shown at once. It tears.",
          "No tearing, the most latency.",
          "The screen waits for the game. Needs a G-Sync or FreeSync display.",
          "Each frame starts late and lands between two refreshes. No tearing, the lowest latency on a normal display." },
        "tears, as breaks in the moving bars.", NULL },
    [MU_VIDEO_VRRDELAY] = {
        "With VRR: each frame starts as late as its work allows, so your buttons are read later, and the frames are evenly spaced.",
        { "Off", "On" },
        { "The frame starts right away and is shown when ready.",
          "The frame starts just in time. Needs fullscreen." },
        "the time from your buttons to the screen.", NULL },
    [MU_VIDEO_FLIP] = {
        "The moment a frame is handed to the screen. Auto learns it by itself. Change it only when you see a tear that stays.",
        { NULL },
        { "Tear at the top: go lower.",
          "Tear at the bottom: go higher." },
        "tears, and which way they move.", NULL },
    [MU_VIDEO_REFLEX] = {
        "NVIDIA cards only. Starts each frame as late as the card allows. Frame Delay, VRR Delay, a CRT and CRT Beam do this themselves, so it is not used with them.",
        { "Off", "On", "Boost" },
        { "Frames can wait in line for the card.",
          "No line, so lower latency.",
          "Also keeps the card at full speed. Uses more power." },
        "the time from your buttons to the screen.", NULL },
    [MU_VIDEO_TOP] = {
        "How many lines at the top your TV hides behind its edge. A late frame that tears there is never seen.",
        { NULL },
        { "Raise it until red just shows, then go back one." },
        "red lines are the hidden ones. Green must show.", NULL },
    [MU_VIDEO_BOTTOM] = {
        "The same at the bottom of the TV. At 0, an early frame waits until the whole picture is drawn.",
        { NULL },
        { "Raise it until red just shows, then go back one." },
        "red lines are the hidden ones. Green must show.", NULL },
    [MU_VIDEO_WAIT] = {
        "How many lines the PC waits after the picture's end before it changes frames. Some drivers count a little early.",
        { NULL },
        { "Raise it if the very bottom tears." },
        "tears at the bottom edge.", NULL },
    [MU_VIDEO_BUDGET] = {
        "How much time each frame keeps for its work, from how long the last frames took.",
        { "95%", "98%", "99%", "99.5%" },
        { "Covers 95 of 100 frames. Lowest latency, most tears.",
          "The usual choice.",
          "Fewer tears.",
          "Fewest tears, most latency." },
        "late frames and tears, counted as they happen.", NULL },
    [MU_VIDEO_ROOM] = {
        "Online, the game sometimes plays frames again when a button arrives late. This keeps time for it.",
        { "None", "2 frames", "4 frames", "Full" },
        { "Lowest latency. A rollback tears.",
          "Room for short ones.",
          "Room for most.",
          "Room for the longest, 7 frames." },
        "the timing strip. Rollbacks only happen online.", "Drawing" },
    [MU_VIDEO_TEAR] = {
        "Opens the whole screen test for Sync. Every section has one: press Y.",
        { NULL },
        { NULL },
        "tears, as breaks in the moving bars.", NULL },
    [MU_VIDEO_LOAD] = {
        "Keeps the processor busy for this long, once a second, so one frame is late. It stands for a heavy moment in a match, or a rollback. It does not test your graphics card.",
        { NULL },
        { "It turns off when you leave this screen." },
        "the slow frame is made on purpose. Where it lands is real.", "Simulated" },
    [MU_VIDEO_ASPECT] = {
        "The shape of the picture in the window.",
        { "Auto", "73:60", "4:3", "16:9", "Stretch" },
        { "73:60, or 16:9 when Widescreen is on.",
          "The shape Melee's camera draws.",
          "Slightly wider than the game's own.",
          "Only right with Widescreen on, or it is stretched.",
          "Fills the window, whatever its shape." },
        "the circle is round when the shape is right.", NULL },
    [MU_VIDEO_WIDTH] = {
        "How wide the picture is on the TV.",
        { NULL },
        { "Set it so the circle is round and the green edge just shows." },
        "your TV's own edges.", NULL },
    [MU_VIDEO_WIDE] = {
        "Slippi's widescreen code: the camera sees more at both sides.",
        { "Off", "On" },
        { "The game's own view.",
          "A 16:9 view. Set Aspect to Auto or 16:9 with it." },
        "the new shape. The wider view is seen in a match.", NULL },
    [MU_VIDEO_HPOS] = {
        "Moves the picture on the TV.",
        { NULL },
        { "Lower goes left, higher goes right." },
        "your TV's own edges.", NULL },
    [MU_VIDEO_VPOS] = {
        "Moves the picture on the TV, a line at a time.",
        { NULL },
        { "Lower goes up, higher goes down." },
        "your TV's own edges.", NULL },
    [MU_VIDEO_RESOLUTION] = {
        "How many pixels the game is drawn with. More is sharper, and more work for the graphics card.",
        { NULL },
        { "Auto takes the largest that fits the window. 1X is 640 x 480." },
        "steps on the slanted lines, and the real drawing time.", NULL },
    [MU_VIDEO_AA] = {
        "Smooths the stepped edges of fighters and stages. More work for the graphics card.",
        { "Off", "2x", "4x", "8x" },
        { "Edges as they are.",
          "A little smoother.",
          "Smooth.",
          "Smoothest, and the most work." },
        "steps on the slanted lines, and the real drawing time.", NULL },
    [MU_VIDEO_TEXTURES] = {
        "Keeps floors and walls sharp when you see them at an angle.",
        { NULL },
        { "Higher is sharper far away. It costs very little on most cards." },
        "the far end of the floor.", NULL },
    [MU_VIDEO_SHADERS] = {
        "What happens when something new appears and the graphics card is not ready to draw it.",
        { "Original", "Uber", "Hybrid" },
        { "It is left out or drawn plainly for a frame or two.",
          "One big program draws everything. Nothing is ever late, but the card works harder.",
          "The big program draws it until its own is ready." },
        "the first time something new is drawn: a hole, or none.", "Drawing" },
    [MU_VIDEO_RENDERER] = {
        "What draws the game. They should all look the same.",
        { "Vulkan", "Direct3D 12", "Direct3D 11" },
        { "The main one.",
          "For a PC where Vulkan does not start or runs poorly.",
          "For a PC without Direct3D 12." },
        "the same picture, and the real drawing time.", NULL },
    [MU_VIDEO_DEFLICKER] = {
        "Blends each line a little with the ones beside it, as the GameCube does for a television.",
        { "Off", "On" },
        { "Sharper.",
          "Softer, and thin lines stop flickering on a 480i TV. A MiSTer gets the picture without it." },
        "thin lines in the picture.", NULL },
    [MU_VIDEO_BEAM] = {
        "Shows each frame as a moving band of light, as a CRT does. Much less blur when things move.",
        { "Off", "On" },
        { "The whole picture stays lit, and your eyes smear it.",
          "For displays at 120 Hz to 960 Hz in steps of 60. Turn off the display's own strobing and HDR." },
        "blur. Follow a fighter with your eyes.", NULL },
    [MU_VIDEO_BRIGHT] = {
        "Light against clarity. Lower is clearer in motion, and darker.",
        { NULL },
        { "About 70% suits 240 Hz and up. About 50% suits 120 Hz." },
        "blur and brightness.", NULL },
    [MU_VIDEO_GAMMA] = {
        "Your display's own gamma, usually 2.2 or 2.4. Wrong, it shows as faint bands that move.",
        { NULL },
        { "Set it so the grey square melts into its lines." },
        "the grey square, on your own display.", NULL },
    [MU_VIDEO_SCAN] = {
        "The way the band of light moves.",
        { "Off", "Down", "Up", "Right", "Left" },
        { "No band: the whole picture flashes each frame.",
          "As a CRT. Suits most displays.",
          "For a display turned over.",
          "For a display on its side.",
          "For a display on its other side." },
        "the motion. The band itself is too fast to see.", NULL },
    [MU_VIDEO_START] = {
        "Where the band of light starts. 0% is the top, as on a CRT.",
        { NULL },
        { "Change it if a band or a tear stays in one place." },
        "where such a band sits.", NULL },
    [MU_VIDEO_LCD] = {
        "Keeps an LCD from holding a faint picture. Only needed at 120, 240 or 360 Hz.",
        { "Off", "On" },
        { "For an OLED.",
          "For an LCD." },
        "it takes minutes to build up.", "Cannot be shown" },
    [MU_VIDEO_TIMING] = {
        "How frames fit the display with Frame Delay.",
        { "Steady", "Stretch" },
        { "Every frame's scan is the same length, the cleanest picture.",
          "Less delay online, but now and then a scan is a refresh longer or shorter, which can flicker." },
        "how many refreshes each frame gets.", NULL },
};

int vm_pc(void) { return V.r[MU_VIDEO_OUTPUT].v == 0; }
int vm_tv(void) { return V.r[MU_VIDEO_OUTPUT].v > 0; }

int vm_shown(int row, int full)
{
    const VmState* r = V.r;
    const int out = r[MU_VIDEO_OUTPUT].v;
    switch (row) {
    case MU_VIDEO_MISTER: case MU_VIDEO_LZ4: return out == 2;
    case MU_VIDEO_CLOCK: return out == 1;
    case MU_VIDEO_DISPLAY: case MU_VIDEO_WINDOW: case MU_VIDEO_ASPECT: return out != 1;
    case MU_VIDEO_LINES: case MU_VIDEO_TVTYPE: case MU_VIDEO_TOP: case MU_VIDEO_BOTTOM: case MU_VIDEO_WAIT: case MU_VIDEO_BUDGET:
    case MU_VIDEO_ROOM: case MU_VIDEO_WIDTH: case MU_VIDEO_HPOS: case MU_VIDEO_VPOS: return out != 0;
    case MU_VIDEO_REFLEX: return out == 0;
    case MU_VIDEO_VRRDELAY: return out == 0 && r[MU_VIDEO_SYNC].v == 2;
    case MU_VIDEO_FLIP:
        return out == 0 && r[MU_VIDEO_BEAM].v == 0 &&
               (r[MU_VIDEO_SYNC].v == 3 || (r[MU_VIDEO_SYNC].v == 2 && r[MU_VIDEO_VRRDELAY].v == 1));
    case MU_VIDEO_TEAR: return !full;
    case MU_VIDEO_LOAD: return full;
    case MU_VIDEO_BEAM: return 1;
    default: return vm_row[row].sec != MOTION || (out == 0 && r[MU_VIDEO_BEAM].v == 1);
    }
}

int vm_live(int sec, int full, u8* list)
{
    int i, n = 0;
    for (i = 0; i < MU_VIDEO_SETTINGS; i++) {
        if (vm_row[i].sec == sec && vm_shown(i, full)) {
            list[n++] = (u8) i;
        }
    }
    return n;
}

int vm_locked(int row)
{
    return (vm_tv() && (row == MU_VIDEO_SYNC || row == MU_VIDEO_RESOLUTION || row == MU_VIDEO_AA || row == MU_VIDEO_BEAM)) ||
           (row == MU_VIDEO_DEFLICKER && V.r[MU_VIDEO_OUTPUT].v == 2);
}

static char* add(char* to, const char* s) { while (*s != 0) { *to++ = *s++; } *to = 0; return to; }
static char* number(char* to, int v)
{
    char d[12];
    int n = 0;
    do {
        d[n++] = (char) ('0' + v % 10);
    } while ((v /= 10) > 0);
    while (n > 0) {
        *to++ = d[--n];
    }
    *to = 0;
    return to;
}

const char* vm_value(int row)
{
    static char kept[8][40];
    static int at;
    const VmRow* r = &vm_row[row];
    const int v = V.r[row].v, off = abs(v);
    char *s, *p;
    if (vm_locked(row)) {
        return row == MU_VIDEO_SYNC ? "FRAME DELAY" : row == MU_VIDEO_RESOLUTION ? "1X" : "OFF";
    }
    s = p = kept[at++ & 7];
    *p = 0;
    switch (row) {
    case MU_VIDEO_WINDOW:
        if (V.sizes > 0) {
            const int* q = V.size[v < V.sizes ? v : V.sizes - 1];
            number(add(number(p, q[0]), " X "), q[1]);
        }
        return s;
    case MU_VIDEO_MISTER:
        if (v == 0) {
            return "AUTOMATIC";
        }
        strcpy(s, V.s.mister);
        for (; *p != 0; p++) {
            *p = *p >= 'a' && *p <= 'z' ? (char) (*p - 32) : *p;
        }
        return s[0] != 0 ? s : "FOUND";
    case MU_VIDEO_FLIP:   /* twentieths of a millisecond */
        if (v == 0) {
            return "AUTO";
        }
        p = add(number(add(p, v > 0 ? "+" : "-"), off / 20), ".");
        p = number(p, off % 20 / 2);
        add(p, off % 2 ? "5 MS" : "0 MS");
        return s;
    case MU_VIDEO_WAIT: add(number(p, v), v == 1 ? " LINE" : " LINES"); return s;
    case MU_VIDEO_GAMMA: number(add(number(p, v / 10), "."), v % 10); return s;
    case MU_VIDEO_HPOS: case MU_VIDEO_VPOS: number(add(p, v > 0 ? "+" : v < 0 ? "-" : ""), off); return s;
    case MU_VIDEO_WIDTH: case MU_VIDEO_BRIGHT: case MU_VIDEO_START: add(number(p, v), "%"); return s;
    default: break;
    }
    if (r->n > 0) {
        return r->word[v < r->n ? v : 0];
    }
    number(p, v);
    return s;
}

const char* vm_say(int row)
{
    int v = V.r[row].v;
    if (vm_locked(row)) {
        return row == MU_VIDEO_BEAM ? "A CRT does this by itself." : row == MU_VIDEO_DEFLICKER ? "A MiSTer gets the picture without it."
                                                                                           : "The CRT sets this.";
    }
    if (row == MU_VIDEO_MISTER && V.looking) {
        return "Looking for a MiSTer...";
    }
    if (row == MU_VIDEO_MISTER && v == 0 && V.s.found == 0) {
        return "No MiSTer answered.";
    }
    v = v > 4 ? 4 : v;
    while (v > 0 && says[row][v] == NULL) {
        v--;
    }
    return says[row][v];
}
