// The launcher: a menu in Melee's own look, shown in the game window before the game boots and
// driven by the controller. It edits app::Settings (settings.ini) and ends by booting the game.
// This part is the menu itself (pages, navigation, drawing); main.cpp supplies the window, the
// controllers and the disc.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <climits>
#include <cstdint>
#include <functional>
#include <memory>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include "canvas.h"
#include "menu_art.h"
#include "settings.h"
#include "replay_library.h"
#include "effects.h"
#include "fighter_model.h"
#include "match_camera.h"
#include "match_hud.h"
#include "stage_model.h"
#include "lobby_screen.h"
#include "nucleus_install.h"
#include "lobby_spectate.h"
#include "tour_kit.h"

namespace launcher {
struct Highlight;   // highlights.h
struct EventClip;   // event_clip.h
struct LinkWindow;  // launcher_host.h
class CosmeticsUi;  // cosmetics_ui.h
class SelectPreview;  // select_preview.h
}  // namespace launcher
namespace cosmetics_audio::library { struct Sound; }   // runtime/cosmetics_audio/library.h
namespace launcher {

// One frame of input, after edge detection and auto-repeat: true on the frame a button counts.
struct Buttons {
  bool up = false, down = false, left = false, right = false;
  bool a = false, b = false, start = false;
  bool any = false;   // anything at all held (a rebind starts listening once everything is let go)
  uint16_t pad = 0;   // the GameCube buttons held right now on any controller (PAD bits; for recording combinations)
  bool escape = false;   // Esc on the keyboard, held (cancels recording a combination)
  bool l = false, r = false;   // the shoulder buttons (Page Up / Page Down): pages of a replay's statistics
  bool x = false;              // X (Tab on the keyboard): a replay's statistics from the replay list
  bool y = false;              // Y (the Y key): a replay in the logging player
  bool z = false;              // Z (the Z key): how close the replay timeline is
  // The C-stick (, . [ ] on the keyboard), on the replay timeline: one frame back or on, slower or faster.
  bool c_left = false, c_right = false, c_down = false, c_up = false;
  float stick_c[2] = {0, 0};   // the C-stick as far as it is pushed (-1 to 1, right and up): turning a model
  // While a lobby screen takes text (Menu::wants_text): what was typed on the keyboard this frame ('\b'
  // Backspace, '\n' Return), and Ctrl+V pressed (any time).
  std::string typed;
  bool paste = false;
  // Each controller apart (the lobby's guests play on their own): its PAD buttons held, with the stick read as the
  // D-pad's directions (left 1, right 2, down 4, up 8), and which are plugged in. Every controller is here, also
  // those the merged fields above leave out (a lobby guest's).
  uint16_t ctrl[4] = {};
  uint8_t ctrl_on = 0;
};

// Turns held controls into Buttons: presses count once, directions repeat while held.
class ButtonRepeat {
public:
  // held: the same fields, true while held. dt: seconds since the last frame.
  Buttons update(const Buttons& held, double dt);
private:
  Buttons last_{};
  double held_for_[6] = {}, next_repeat_[6] = {};
};

enum class Outcome { None, Play, Quit, Restart };

// The controllers' settings as the Controls page sees them (app/controls.h on Windows).
struct ControlsAccess {
  std::vector<std::string> sources;                          // what a port can be fed by
  std::function<int(int port)> source;                       // index into sources
  std::function<void(int port, int source)> set_source;
  std::function<bool(int port)> connected;
  std::function<std::vector<int>(int port)> actions;         // what the port's device can bind
  std::function<std::string(int action)> action_label;
  std::function<std::string(int port, int action)> binding;  // the bound input's name
  std::function<void(int port)> reset;
  std::function<void(int port)> capture_begin;               // listen on the port's device
  std::function<int(int port, int action)> capture_poll;     // 0 waiting, 1 bound, -1 cancelled
  std::function<void()> capture_cancel;
};

// Frame delay as the tear test shows it (app/crt_mode.h's CrtLive). Lines are field lines.
struct TearInfo {
  int active_lines = 0;
  int top_hidden = 0, bottom_hidden = 0, flip_wait = 0;   // as applied
  int start_line = 0, window_start_line = 0, deadline_line = 0, last_tear_line = -1;
  long frames = 0, late = 0, visible_tears = 0;
  double budget_ms = 0, mean_wait_ms = 0;
};
struct TearAccess {
  std::function<bool(TearInfo&)> info;   // false: CRT mode is not running (no test)
  std::function<void()> apply;           // the settings' hidden lines, flip wait and budget share, live
  std::function<void()> reset;           // the counts from zero
  std::function<void(double ms)> work;   // keeps the CPU busy this long: a load spike
};

// Phillip's AI (runtime/hle/phillip_models.h and phillip_ai.h on Windows), as the AI pages see it.
struct AiModel {
  std::string name;            // the file's name ("fox_d18_vs_marth_v3")
  std::string label;           // "Fox vs Marth"
  std::string plays;           // "Fox", "Captain Falcon": the characters it plays, full names
  std::string against;         // "Marth", "any character"
  std::string kind;            // "imitation", "rl"
  std::string version;         // "v6.2" (from the name), "-" when it has none
  int delay = 0;               // frames
  double mb = 0;
  bool present = false;        // downloaded
  int download = 0;            // 0 none, 1 waiting, 2 downloading, -1 the last attempt failed
  double progress = 0;         // 0..1
  std::string error;
};
// What a port can be given besides one AI (phillip_models.h, Preset): the AI follows the match.
struct AiPreset {
  std::string id;              // as the settings keep it: "*", "@master", "@mang0"
  std::string name;            // "Auto", "Master", "Mang0"
  std::string fighter;         // a pro's only one, full name; empty: any
  std::string text;            // what it does
};
struct AiAccess {
  std::vector<AiPreset> presets;                    // Auto first
  std::function<std::vector<AiModel>()> models;     // every published model, sorted
  std::function<uint64_t()> generation;             // changes when the list or a download changes
  std::function<void()> refresh;                    // fetch the list again
  std::function<int()> refresh_state;               // 0 idle, 1 fetching, -1 the last fetch failed
  std::function<std::string()> refresh_error;
  std::function<std::string()> index_date;          // when the list was fetched; empty: never
  std::function<void(const std::string&)> download, cancel;
  std::function<bool(const std::string&)> remove;
  std::function<std::vector<std::string>(const std::string& model)> names;   // who it can play like, its default first
  std::function<std::string()> runtime_problem;     // empty when onnxruntime loads; else why not
  std::string folder;                               // where the models go
};

// The replay browser: the replays folder, read through the replay library (runtime/hle/replay_library.h).
struct ReplayAccess {
  std::function<std::vector<replay::Summary>()> scan;                        // newest first; the index file makes it quick
  std::function<bool(const std::string& path, replay::Stats& out)> stats;
  // Saves frames start..end of a replay as a replay of its own (the Clips folder beside it). The new
  // file's path, or empty with *why.
  std::function<std::string(const std::string& path, int32_t start, int32_t end, std::string* why)> save_clip;
  // Frames start..end for Training CE's Lab (replay_library.h write_lab_part): the player on port `you` is played,
  // the other repeats the replay or stands still. now: the game goes there as the launcher closes; otherwise the part
  // is kept with the Lab's recordings. False with *why.
  std::function<bool(const std::string& path, int32_t start, int32_t end, int you, bool still, bool now, std::string* why)> lab;
  std::string folder;                                                        // shown on the page
  // The list as a thread reads it: refresh() looks again (what is known is there at once), list() is the replays so
  // far, generation() changes with it, reading() how many never read before are left to read. Empty: scan() alone.
  std::function<void()> refresh;
  std::function<std::vector<replay::Summary>()> list;
  std::function<uint64_t()> generation;
  std::function<bool(size_t* done, size_t* total)> reading;
  // Another folder for the replays, UTF-8 (empty: the game's own): where the game records and what the list shows.
  // False with *why when nothing can be written there.
  std::function<bool(const std::string& path, std::string* why)> set_folder;
  std::function<std::string()> own_folder;                                   // the game's own, in full
  std::function<std::vector<std::string>()> drives;                          // "C:\\"...: where choosing a folder starts
  std::function<std::vector<std::string>()> slippi_folders;                  // where Slippi's replays are, those that exist
  // Plays a replay in the logging player (melee_port_playback, its own window), which writes the
  // game's state every frame beside it (StateLogs\<name>\). What happened, in words, either way.
  std::function<bool(const std::string& path, std::string* message)> play_logged;
  // This player's connect codes (Slippi's, YouGame's): the browser's Player filter lists them first.
  std::function<std::vector<std::string>()> my_codes;
};

// YouGame (runtime/online/yg_session.h): Settings > Online > YouGame, a page with the account, Sign in and
// Sign out. Empty functions: no YouGame row.
struct YouGameAccess {
  std::function<std::string()> account_value, account_describe;   // the Account row
  std::function<std::string()> sign_in_value, sign_in_describe;   // the Sign in row (the code while it waits)
  std::function<bool()> signed_in;
  std::function<void()> sign_in;    // A on Sign in: asks YouGame for a code, or cancels the one showing
  std::function<void()> sign_out;   // Yes to the Sign out question
  std::function<void()> tick;       // every frame: a new code is copied to the clipboard and YouGame's page opened
};

// Cosmetics > Audio (audio_pages.inc): what its pages reach of the program. Empty functions: no Audio page.
struct AudioAccess {
  // Windows' own file window, for one song file: its path (UTF-8), "" when cancelled. `why`: why it cannot be shown now.
  std::function<std::string(std::string* why)> pick;
  std::function<void(const std::string& hps_path)> play;   // a song file on the game's music player; "": stop, the game's song back
  std::function<double()> position;                        // seconds into it; -2 not started yet, -1 over
  std::function<void(int song)> play_game;                 // one of the disc's songs by its number (stage_songs.h), the same way
  // The loop editor's: sound it keeps (interleaved stereo, 16-bit units, 32 kHz) from frame `start` to `end`, then from
  // `loop` again and again (SIZE_MAX: once). position() is then seconds from the sound's first frame.
  std::function<void(std::shared_ptr<const std::vector<float>> stereo, size_t start, size_t end, size_t loop)> play_sound;
  std::function<std::vector<std::string>()> dropped;       // the files dropped on the game's window since last asked
  // Sound effects (runtime/cosmetics_audio/sfx.h): a file of the disc as the disc has it, by its path; and the game
  // told that one of the player's sounds changed (they are laid over the disc again).
  std::function<bool(const std::string& path, std::vector<uint8_t>& out)> disc_plain;
  std::function<void()> sfx_changed;
};

// What the replay page shows this frame, for its music and sound (replay_audio.h).
struct ReplayHeard {
  std::string match;               // which replay (its file)
  int stage = -1, ground = -1;     // the stage as the menus count them, and as its files do
  std::vector<int> characters;     // the fighters' numbers on the character select
  bool playing = false;            // it plays (not paused, and there is more of it)
  bool ended = false;              // it stands on its last frame
  bool jumped = false;             // this frame does not follow the last one shown
  bool restarted = false;          // it plays from its start again
  const std::vector<SoundEvent>* sounds = nullptr;   // the match's sounds of this frame; none: played fast
};

struct Environment {
  std::function<bool(uint32_t address, void* dst, uint32_t size)> dol_read;   // main.dol data by console address
  std::function<bool(const char* name, std::vector<uint8_t>& out)> disc_file; // a file of the disc's root folder
  // The room's match in the small window: a player's own skin (hle/cosmetics_host.h room_look). Empty: the disc's looks.
  std::function<bool(int port, int subject, int kind, int& costume, std::function<void(const char* name, std::vector<uint8_t>& bytes)>& paint)> room_look;
  // The waiting screen's portraits: a player's own (hle/cosmetics_host.h room_portrait). Empty: the disc's.
  // `match`: a port of the match that was watched, else of the room.
  std::function<int(bool match, int port, int character, int& costume, uint64_t& key, std::vector<uint8_t>& texels)> room_portrait;
  std::function<std::string()> pick_disc;      // asks for another disc image; empty when cancelled
  std::function<void()> save;                  // writes the settings (called when a page with changes is left)
  std::function<void(int)> sound;              // plays a menu sound (menu_sounds.h: move, select, back, error)
  std::function<void()> changed;               // a setting changed (the volume applies at once)
  bool d3d11_available = true;
  bool d3d12_available = true;
  std::vector<std::pair<std::string, std::string>> audio_devices;   // output devices: id, name
  ControlsAccess controls;                     // empty functions: no Controls page
  bool crt_available = false;                  // this build has CRT mode
  std::string crt_status;                      // what CRT mode is doing this session
  TearAccess tear;                             // the tear test (CRT mode running)
  std::function<std::vector<std::string>()> find_misters;   // Groovy MiSTers on the network (app::crt_find_misters)
  bool vanilla_disc = true;                    // the disc's main.dol is retail NTSC 1.02
  std::string version;                         // shown small in a corner
  // The in-game menu (opened with the menu buttons while the game runs): Play resumes, B on the main
  // page resumes too, and settings that need the program started again are shown but not changeable.
  bool in_game = false;
  std::function<bool()> should_close;          // checked every frame: true closes the menu (resumes)
  // The launcher over the running game (the main launcher once the game has booted): the game keeps
  // going behind it, muted and without the controllers, and its picture is in the preview window.
  bool live = false;
  // The row under the cursor names a preview scene (a stage with a code on or off...): asked whenever
  // that changes, empty for the game as it is. The live launcher puts the game in that scene.
  std::function<void(const std::string& scene)> preview_scene;
  AiAccess ai;                                 // empty functions: no AI pages
  ReplayAccess replays;                        // empty functions: no Replays page
  YouGameAccess yougame;                       // empty functions: no YouGame row on the Online page
  LobbyAccess lobby;                           // empty functions: no lobby page (lobby_screen.h)
  AudioAccess audio;                           // empty functions: no Audio page in Cosmetics
  // Cosmetics > Character select's Try it: the game's own select opens in that style (0 Melee, 1 Smash 64) once the
  // menu has closed, and the page again after it. Empty: no Try it row (the Recomp).
  std::function<void(int style)> try_select;
  bool nucleus = false;                        // Cosmetics > SSBM Nucleus: the site can be asked (runtime/cosmetics/nucleus_net.h was started)
  std::function<void(const ReplayHeard& now)> heard;   // the replay page's music and sound, told every frame it shows a match; empty: silent
  std::function<int(int sound)> sound_length;          // how many frames one of the match's sounds lasts, 0: not known
  // The text of the code set the game was compiled with (Sys/GameSettings/GALE01r2.ini): the Codes
  // page lists what it compiles. Empty: the page has the switches only.
  std::function<std::string()> code_ini;
  // portraits.ini (beside settings.ini): per character adjustments of the replay page's fighters.
  // Returns its text, writing portraits_ini_template() first when the file is missing.
  std::function<std::string()> portraits_ini;
};

// The replay page's fighters, adjusted per character and side (portraits.ini): how close (zoom),
// moved sideways and up (percent of the panel), turned (degrees), which versus screen pose (0 the
// left side's, 1 the right side's, -1 the side's own) and mirrored.
struct PortraitTweak { float zoom = 1, x = 0, y = 0, turn = 0; int pose = -1; bool flip = false; };
// portraits.ini as first written: every character's left and right portrait at their defaults, explained.
std::string portraits_ini_template();
// Its text read: a tweak per character (external id 0..25) and side, at character * 2 + side.
std::vector<PortraitTweak> parse_portraits_ini(const std::string& text);

// One code set of GALE01r2.ini that the game compiles, and the codes inside it (the "#" names of its
// lines), for the Codes page.
struct CodeSet {
  std::string name, authors, notes;   // "Required: General Codes", "Achilles, Dan Salvato...", its "*" lines
  std::vector<std::string> codes;     // "Unlock All Characters and Stages [Datel]", "External/UCF 0.84/UCF/UCF SDI.asm"...
};
// The compiled sets, in the file's order: those in [Gecko_Enabled] and the ones the port switches at run
// time (Widescreen, Lagless FoD), as port/recomp/gecko.py load_ini picks them.
std::vector<CodeSet> compiled_code_sets(const std::string& ini);

struct LobbyPainter;   // the lobby's drawing (lobby_screen.cpp)

class Menu {
public:
  Menu(app::Settings& settings, Environment env);
  ~Menu();
  // Reads the font and the menu art from the disc into the canvas. False when the font is missing
  // (the launcher cannot write anything); missing art only makes it plainer.
  bool load(Canvas& canvas);
  // Opens a page by name at start ("video" after a restart that changed video settings).
  void open_page(const std::string& name);
  // In the game, opened on a page by a row of Melee's own menus (Data > Replay): B on that page closes
  // the menu, back to the game's menu, instead of going up to the page's parent.
  void set_close_page(const std::string& name);
  // The page to open after a restart, or "play" when the restart should go straight into the game.
  std::string page_name() const;
  Outcome update(const Buttons& pressed, double dt);
  void draw(Canvas& canvas) const;
  const MenuArt& art() const { return art_; }
  // A lobby screen takes text now (a name, a code, a chat line): the keyboard's letters, Backspace and
  // Return go to it instead of the buttons they stand for (launcher_host.cpp read_held).
  bool wants_text() const;

private:
  struct Item;
  struct Page;
  void build_pages();
  void mark_restart_items();
  void build_buttons_page(Page& p);
  void build_ai_page(Page& p);
  void build_downloads_page(Page& p);
  void build_mine_page(Page& p);
  void build_code_list_page(Page& p);
  int visible_rows(const Page& p) const;
  void enter(int page);
  Outcome leave();
  void draw_background(Canvas& c) const;
  // The rows of `p`: `rows` -1 none (the frame alone), 0 at rest, 1 leaving along the drum's path (progress k, 0..1), 2 arriving
  // (k, 0 at the preview window, 1 in place). `frame`: the list's frame, column titles and scroll marks too.
  void draw_list(Canvas& c, const Page& p, bool frame = true, int rows = 0, float k = 0.0f) const;
  void draw_preview(Canvas& c, const Page& p) const;
  // `rect` (x0, y0, x1, y1): drawn in that panel instead (the replay browser's left panel).
  void draw_description(Canvas& c, const Page& p, const float* rect = nullptr) const;
  // The replay browser (the replay list): the match in a 4:3 window at the top between two panels,
  // the replays below as a wide list with columns and the players' stock icons.
  bool browser(const Page& p) const;
  void draw_browser(Canvas& c, const Page& p) const;
  void draw_browser_row(Canvas& c, const Item& it, bool sel, float x, float date_right, float cy, float px) const;
  // The disc's stock icons (IfAll.usd, Stc_scemdls' texture animation), by gm_80168B34's index.
  void load_stock_icons(Canvas& c);
  // One of them as a picture; character -1: the Smash logo, the HUD's icon for nobody.
  Texture stock_texture(int character, int costume) const;
  void stock_icon(Canvas& c, int character, int costume, float x, float y, float s, float alpha) const;
  std::vector<Texture> stock_icons_;
  // The replay browser's filters: a panel left of the match (Z moves the cursor between it and the
  // list; A on a filter opens its values in a list; left and right step through them).
  struct ReplayFilter {
    int character = -1, against = -1, stage = -1;   // -1: any
    std::string player;                              // a connect code, or a name offline; empty: anyone
    int result = 0;                                  // any, won, lost (as one of my_codes_)
    int type = 0;                                    // all, online, offline, against a CPU, with Phillip
    bool starred = false;
    int sort = 0;                                    // newest, oldest, longest, shortest
  };
  struct FilterOption {
    int value = -1;                                  // the field's number (character, stage, result...)
    std::string key, label;                          // Player: the code or name; what the list says
    int count = -1;                                  // replays it would show (-1: not counted)
    bool divider = false;                            // a line, not a value
    int icon = -1, costume = 0;                      // a character's stock icon beside it
  };
  ReplayFilter filter_;
  std::vector<replay::Summary> all_replays_;       // the folder's, newest first (replays_: what the list shows)
  std::set<std::string> stars_;                    // starred replays' file names (starred.txt in the replays folder)
  bool stars_loaded_ = false, my_codes_loaded_ = false;
  uint64_t replays_gen_ = 0;                       // the list's generation when all_replays_ was taken
  std::vector<std::string> my_codes_;
  bool filter_focus_ = false;
  int filter_cursor_ = 0;
  bool drop_open_ = false;                         // a filter's values are open
  int drop_cursor_ = 0, drop_scroll_ = 0;
  std::vector<FilterOption> drop_;
  uint16_t last_pad_ = 0;                          // the pad last frame (for Z presses)
  int replays_menu_page_ = -1, replay_settings_page_ = -1, folder_page_ = -1;
  std::vector<std::string> slippi_found_;            // Slippi's replay folders, looked up as the settings page opens
  std::string folder_at_, folder_shown_, folder_note_;              // the Replay folder page's folder (empty: the drives), the one its rows are of, why it can't be used
  std::vector<FilterOption> filter_options(int field) const;
  int filter_current(int field, const std::vector<FilterOption>& options) const;
  void filter_set(int field, const FilterOption& o);
  bool filter_match(const replay::Summary& r, const ReplayFilter& f) const;
  void apply_filters(Page& p);
  void toggle_star(size_t k);
  Outcome update_filters(const Buttons& in);
  void draw_filters(Canvas& c) const;
  std::string filter_value(int field, int* icon) const;
  void draw_dropdown(Canvas& c) const;
  Outcome update_tear(const Buttons& in);
  void draw_tear(Canvas& c) const;
  void text(Canvas& c, float x, float y, float px, Color color, const std::string& s, float skew = 0.0f, bool shadow = true) const;
  float text_width(const std::string& s, float px) const;

  app::Settings& settings_;
  Environment env_;
  // ---- The look of Melee's menus, measured from Dolphin recordings of the game (the project doc
  // claude/menu-recordings-2026-12-17.md): a colour per Main Menu row that the frame fades to, rings
  // and glows on the selected row, the pages turning like a drum, and the title screen behind it all.
  int theme_index() const;                         // kThemes' entry for the page shown (its Main Menu row)
  Color light_now_{90, 115, 255}, light_from_{90, 115, 255}, light_to_{90, 115, 255};
  float light_k_ = 1.0f;                           // 0..1 through the 15-frame fade
  Color tab_now_{90, 115, 255}, tab_from_{90, 115, 255}, tab_to_{90, 115, 255};
  float tab_k_ = 1.0f;                             // the replay page's tabs fade the same way
  int left_page_ = -1, left_row_ = -1;             // the row the cursor last left, whose glow fades
  double left_since_ = -10.0;
  // A page change (A on a link, B back): the rows of the page left go one way round the drum and the
  // new page's come the other, over 14 frames; the title wipes across in 9.
  int tr_from_ = -1, tr_dir_ = 0;
  double tr_since_ = -10.0;
  bool started_ = false;                           // pages opened before the first update do not turn
  float tr_progress() const;                       // 0..1 through the change, 1 when none
  // The title screen's background (GmTtAll's TtlBg_Top, gmtitle.c): its animation loops 130..1330.
  Archive title_archive_;
  mutable HsdModel title_bg_;
  uint32_t title_anim_ = 0, title_matanim_ = 0;
  bool title_ok_ = false;
  float title_eye_[3] = {0, 0, 100}, title_interest_[3] = {}, title_fov_ = 30, title_aspect_ = 1.33333f, title_near_ = 1, title_far_ = 10000;
  std::vector<Light3D> title_lights_;
  Fog3D title_fog_;
  bool title_has_fog_ = false;
  // The lobby's screens are made of Tournament mode's own parts (tour_kit.h).
  TourKit tour_;
  void load_title(Canvas& c);
  void draw_title(Canvas& c) const;
  void draw_confirm(Canvas& c) const;
  // Cosmetics (Data > Cosmetics; cosmetics_ui.h): the subjects, a subject's skins, one skin's rows, its editor.
  int cos_page_ = -1, cos_fighters_page_ = -1, cos_stages_page_ = -1, cos_select_page_ = -1, cos_skins_page_ = -1, cos_skin_page_ = -1, cos_edit_page_ = -1;
  std::unique_ptr<CosmeticsUi> cosmetics_;
  // Cosmetics > Character select: the tab shown (Settings::css_style's numbers), and the select in small.
  std::unique_ptr<SelectPreview> select_preview_;
  int select_tab_ = 0;
  bool select_shown(const Page& p) const;          // the preview window shows it
  void draw_select_list(Canvas& c, const Page& p) const;
  bool cos_stage_ = false, cos_rename_ = false, cos_new_ = false;
  int cos_subject_ = 0, cos_costume_ = 0;
  uint64_t cos_built_ = 0;                         // the skins' generation the rows show
  std::string cos_skin_, cos_note_;                // the skin whose rows are shown; what went wrong, for the description
  bool cosmetics_page(int page) const { return page >= 0 && page >= cos_page_ && page <= cos_edit_page_; }
  // Cosmetics > SSBM Nucleus (nucleus_pages.inc; docs/nucleus-downloads-2026-12-27.md): costumes, stage skins and
  // effects from ssbmnucleus.net. One page with screens of its own, kept as a stack.
  int nuc_page_ = -1;
  struct NucleusView {
    int id = 0, sel = 0;                           // which screen (nucleus_pages.inc's kNuc...), and its cursor
    int kind = 0;                                  // cosmetics::nucleus::Kind
    int subject = -1, stage = -1, pack = 0;        // a grid's: a fighter's, a stage's, or one mod's cards
    std::string name;                              // a grid's title
    cosmetics::nucleus::Card card;                 // a card's page
    bool in_pack = false;                          // reached from its pack: no way into it again
    bool told = true;                              // its download's outcome was said
    mutable bool looked = false;                   // what the check found, for one downloaded before
    mutable std::vector<cosmetics::nucleus::Line> seen;
  };
  std::vector<NucleusView> nuc_stack_;
  bool nuc_newest_ = false;                        // newest first, else most downloaded
  std::string nuc_words_;                          // the search
  bool nuc_search_ = false;                        // its window is open
  std::string nuc_typed_;
  int nuc_key_row_ = 0, nuc_key_col_ = 0;
  std::string nuc_note_;
  double nuc_note_at_ = -10;
  struct NucleusPicture { std::string url; Texture texture; int width = 0, height = 0; bool turned = false; double used = -1; };
  mutable std::vector<NucleusPicture> nuc_pictures_;   // the page's own textures, while it is open
  mutable Canvas::Mark nuc_mark_{};
  mutable uint64_t nuc_decoded_ = 0;               // the frame a picture was last read in
  uint64_t frame_count_nuc_ = 1;
  void open_nucleus();
  void update_nucleus(const Buttons& in);
  void draw_nucleus(Canvas& c) const;
  void nucleus_close(Canvas& c) const;
  void nucleus_note(const std::string& s);
  cosmetics::nucleus::Ask nucleus_ask(const NucleusView& v) const;
  std::vector<cosmetics::nucleus::Card> nucleus_cards(const NucleusView& v, int* state, int* total, std::string* error) const;
  std::vector<std::pair<int, int>> nucleus_stages(int* state, int* read, int* total) const;
  std::vector<int> nucleus_fighters(int kind) const;
  std::vector<std::pair<std::string, int>> nucleus_actions(const NucleusView& v) const;
  const NucleusPicture* nucleus_picture(Canvas& c, const std::string& url) const;
  void draw_nucleus_tile(Canvas& c, const cosmetics::nucleus::Card& k, float x, float y, float w, float h, bool on) const;
  void build_cosmetics_page(Page& p, int page);
  void edit_cosmetics(bool is_new, int slot = 0);
  struct MenuPaint menu_paint() const;
  void draw_cosmetics_window(Canvas& c, const Page& p, float x0, float y0, float x1, float y1) const;
  void draw_cosmetics_edit(Canvas& c) const;
  // Cosmetics > Audio (audio_pages.inc; docs/cosmetics-audio-2026-12-22.md): the player's own songs
  // (runtime/cosmetics_audio/library.h). Audio > Music > My songs > a song; windows for adding a file.
  int aud_page_ = -1, aud_music_page_ = -1, aud_songs_page_ = -1, aud_song_page_ = -1;
  uint64_t aud_built_ = 0;                         // the library's generation the rows show
  std::string aud_song_, aud_note_;                // the song whose rows are shown; what went wrong or was done, for the description
  enum { kAudNone = 0, kAudAdd, kAudFolder, kAudPick, kAudPickSfx };   // (kAudPickSfx: a song for a sound effect)   // (kAudPick: a song for a list)
  int aud_win_ = kAudNone, aud_win_sel_ = 0;       // the window over the page, and its cursor
  std::string aud_win_note_;                       // why Windows' file window cannot be shown
  int aud_fresh_ = 0;                              // the import folder's files not added yet, counted when a page opens
  std::string aud_fresh_names_;
  std::string aud_playing_;                        // the song Play started
  bool aud_play_wanted_ = false;                   // Play, once the song is written again
  std::string aud_added_;                          // the last song added: its page opens when the adding is over
  bool audio_page(int page) const { return page >= 0 && aud_page_ >= 0 && page >= aud_page_ && page <= aud_list_page_; }
  // The song lists (runtime/cosmetics_audio/lists.h): Music > Stages > a stage's list, its two sets.
  int aud_stages_page_ = -1, aud_list_page_ = -1;
  int aud_fighters_page_ = -1, aud_fighter_page_ = -1;   // Music > Fighters > a fighter: its Victory theme and Credits song lists
  // Sound effects (audio_pages.inc; runtime/cosmetics_audio/sfx.h): Sound effects > Fighters > a group's sounds > a sound.
  int aud_sfx_page_ = -1, aud_sfx_fighters_page_ = -1, aud_sfx_list_page_ = -1, aud_sfx_sound_page_ = -1;
  int aud_sfx_group_ = 100;                        // sfx::kAnnouncer, kMenus, or a fighter
  int aud_sfx_id_ = -1;                            // the sound whose page is open
  bool aud_sfx_tried_ = false;                     // the disc's sounds were looked for
  uint64_t aud_sfx_built_ = 0;
  bool audio_sfx_ready();
  void audio_sfx_set(int start, int volume, const std::string& song);
  double aud_np_at_ = -1e9;                        // "Song name in a match": when A last showed it (time_)
  int aud_fighter_ = 8;                            // that fighter (the game's CharacterKind)
  int aud_series_page_ = -1;                       // Music > Series; a series' list is aud_stage_ kSeriesBase + series
  int aud_stage_ = 31;                             // the stage whose list is shown
  bool aud_held_ = false;                          // its "Holding L or R" set
  uint64_t aud_lists_built_ = 0;
  int aud_hearing_ = -1;                           // the list's row being played
  void update_audio_list(const Buttons& in);
  void draw_audio_list(Canvas& c, const Page& p) const;
  // The loop editor (a song's Loop row): the song's whole sound, the two marks on it, what is in view.
  int aud_loop_page_ = -1;
  struct AudioLoop {
    std::shared_ptr<const cosmetics_audio::library::Sound> sound;
    bool wanted = false;                           // the sound is being read: the editor opens when it is there
    size_t start = 0, end = 0;                     // Loop back to, End: frames of the sound
    bool loop = true;
    size_t saved_start = 0, saved_end = 0;
    bool saved_loop = true;
    int sel = 0;                                   // Loop back to, End, Loop
    int zoom = 0;                                  // 0: the whole song
    double centre = 0;                             // the frame in the middle of the view
    int held = 0;                                  // moves in a row: they grow
    double moved_at = -10, restart_at = -1;        // a move while it plays starts it again, once the moves stop
    int playing = 0;                               // 1 across the loop (A), 2 from the start (Y)
    bool ask = false;                              // "Save the loop?"
    int ask_sel = 0;
    std::string note;                              // "Loop saved."
    double note_at = -10;
    bool dirty() const { return start != saved_start || end != saved_end || loop != saved_loop; }
  } aud_ed_;
  void open_audio_loop();
  void update_audio_loop(const Buttons& in);
  void draw_audio_loop(Canvas& c) const;
  void build_audio_page(Page& p, int page);
  bool update_audio(const Buttons& in);            // true: it took the input
  void audio_stop();
  void audio_count_fresh();
  void draw_audio_window(Canvas& c, const Page& p, float x0, float y0, float x1, float y1) const;
  void draw_audio_over(Canvas& c) const;
  // The YouGame lobby's page (lobby_screen.cpp): its own screens over the Tournament-style frame.
  int lobby_page_ = -1;
  std::unique_ptr<LobbyUi> lobby_;
  // The select's door portraits (its 136x188 pictures), made when first drawn: MnSlChr, the texture animation
  // they come from, and the ones made, by external id * 8 + costume.
  std::shared_ptr<Archive> css_archive_;
  uint32_t css_portrait_anim_ = 0;
  mutable std::map<int, Texture> css_portraits_;
  Texture css_portrait(Canvas& c, int character, int costume) const;
  // The costumes of this PC's players, by the select's numbers: vanilla's, then the added ones in use (Data > Cosmetics;
  // Native). own_picture: the portrait or stock icon as they see it in the game, a skin's own where it has one. For their
  // own profiles only: another player's number means another player's skin.
  struct OwnPicture { Texture own; uint64_t key = 0, generation = ~0ull; bool skin = false; };
  mutable std::map<int, OwnPicture> own_pictures_;
  mutable std::map<int, std::vector<int>> own_costumes_;
  mutable uint64_t own_costumes_of_ = ~0ull;   // the store's generation the lists were made at
  const std::vector<int>& own_costumes(int character) const;
  int own_place(int character, int costume) const;              // its place in that list; 0 when it isn't there any more
  int own_step(int character, int costume, int step) const;     // the next one, round
  int own_base(int character, int costume) const;               // the vanilla one it is made on
  Texture own_picture(Canvas& c, bool portrait, int character, int costume) const;
  void load_css_portraits(Canvas& c);
  Texture smash_logo_;               // shown where no character is chosen
  void load_smash_logo(Canvas& c);
  int home_controller_ = 0;          // this PC's player's controller
  const LobbyProfile* home_profile() const;
  friend struct LobbyPainter;
  friend struct SpectatePainter;
  Outcome update_lobby(const Buttons& in, double dt);
  // The tournament's pages (lobby_tour_input.inc).
  void tour_note(const std::string& s, bool bad);
  void tour_setup_open();
  void tour_open();
  void tour_go(int match);
  void tour_watch(int room);
  void tour_answer(const Buttons& in);
  void update_tour_window(const Buttons& in);
  bool update_tour(const Buttons& in);
  bool update_tour_doors(const Buttons& in, const uint16_t press[4], Outcome& out);
  void home_step();                               // Join lobby and friend requests (lobby_home_input.inc)
  void update_home(const Buttons& in);
  void home_answer(const Buttons& in);
  void friend_send(const std::string& username, const std::string& name, bool accept);
  void update_practice(const Buttons& in, bool practise, int ticks);   // the first page's Settings
  void draw_lobby(Canvas& c) const;
  // Groups, guests and profiles (lobby_screen.cpp).
  static FlowKeys flow_keys(const Buttons& in);
  static FlowKeys flow_keys(uint16_t pressed, uint16_t held);
  void update_group_join(const Buttons& in, const uint16_t press[4]);
  void update_new_room(const Buttons& in);
  void save_preset(int at, const std::string& name, const NewRoomView& rules);
  void update_profile_flow(const FlowKeys& k, int main_ctrl, const bool guest_ctrl[4]);
  std::string scene_shown_;   // the last preview scene asked for
  Font font_;
  MenuArt art_;
  std::vector<std::unique_ptr<Page>> pages_;
  int page_ = 0;
  int close_page_ = -1;   // set_close_page
  std::string restart_snapshot_;   // the restart-only settings when the current page was entered
  std::string save_snapshot_;      // every setting when the current page was entered
  double time_ = 0.0;
  float cursor_y_ = 0.0f;          // the cursor glides to the selected row
  float flash_ = 0.0f;             // brightens the cursor on a press
  bool restart_to_play_ = false;
  // Rebinding a button: 1 waiting for every button to be let go, 2 listening on the device.
  int capture_ = 0, capture_action_ = -1;
  // Recording a button combination (Menu buttons, Clip buttons): 1 waits for everything to be let
  // go, 2 waits for the first press, 3 gathers what is held until everything is let go again.
  int combo_state_ = 0;
  uint16_t* combo_target_ = nullptr;
  bool combo_menu_rules_ = false;
  uint16_t combo_peak_ = 0;
  double combo_time_ = 0.0;
  std::string combo_error_;
  double combo_error_time_ = -10.0;
  std::map<const uint16_t*, uint16_t> combo_last_;   // the combination a row had before it was turned Off
  double capture_time_ = 0.0;
  int controls_port_ = 0;          // the port whose buttons the Buttons page shows
  bool rebuild_buttons_ = false;   // Start pressed with settings that need a restart: boot the game after it
  // Rows that come and go with another row's value (Video > VRR + Frame delay, shown with Sync on VRR):
  // put in or taken out at the start of each update, never while rows are being walked.
  std::function<void()> place_rows_;
  std::string mister_note_;        // the CRT page's MiSTer row: what the last search found
  // A yes/no question over the dimmed menu (Sign out of YouGame): left and right choose, A picks, B is No.
  bool confirm_open_ = false, confirm_yes_ = false;
  std::string confirm_title_, confirm_text_;
  std::function<void()> confirm_action_;
  // The tear test: a moving pattern over the hidden lines, tuned live from the controller.
  bool tear_test_ = false;
  int tear_row_ = 0, tear_spike_ = 0;   // the selected row; the load spike's size (index into kSpikes)
  long tear_frame_ = 0;
  // The AI pages: the model whose delete waits for a second A, and whether the list was fetched on
  // its own the first time the Downloads page opened without one.
  std::string ai_confirm_;
  bool ai_auto_refreshed_ = false;
  int ai_page_ = -1, downloads_page_ = -1, mine_page_ = -1;
  int ai_pick_port_ = 0;            // the port (0-3) whose row opened the list of downloaded AIs
  // The Codes page's sets, and the one whose codes the code list page shows.
  std::vector<CodeSet> code_sets_;
  int code_set_ = 0, code_list_page_ = -1;
  // Replays: the list page, one replay's page (statistics in tabs, the timeline), and what they show.
  int replays_page_ = -1, replay_page_ = -1;
  std::vector<replay::Summary> replays_;
  replay::Stats stats_;
  int replay_tab_ = 0;               // 0 overview, 1 technique, 2 inputs, 3 timeline
  int32_t timeline_cursor_ = 0;      // frame under the timeline's cursor
  // The timeline (docs/replay-timeline-2026-12-21.md): the moments up and down jump between, how close it is, the part
  // X cuts out, and the window that says what to do with it.
  struct Moment {
    int32_t start = 0, end = 0;
    int combo = -1;                  // into stats_.combos; -1: a stock lost alone, or a clip mark
    int port = -1;                   // who fell, for a stock lost alone
    bool clip = false;               // the clip buttons, pressed at `end`
    int32_t at() const { return clip ? start : start - 30; }   // where the cursor goes for it
  };
  std::vector<Moment> moments_;
  int moment_ = -1;                  // the one jumped to
  void find_moments();
  int moment_now() const;            // the one under the cursor, -1 none
  int timeline_zoom_ = 0;            // 0 the whole match, 1 20 seconds, 2 4 seconds; -1 the simple bar
  int timeline_speed_ = 3;           // into kTimelineSpeeds
  float view_[2] = {0, 1};           // the frames across the box, on their way to where the zoom wants them
  double view_time_ = 0;
  void timeline_view(float out[2]) const;
  bool cut_ = false, cut_end_ = false;   // a part is marked; left and right move its end (else its start)
  int32_t cut_at_[2] = {0, 0};
  bool use_ = false, use_still_ = false;   // the window; the opponent stands still
  int use_row_ = 2, use_you_ = 0;    // use_you_: into sides()
  double use_since_ = 0;
  std::string lab_refusal() const;   // why the part can't go to the Lab, empty when it can
  Outcome update_timeline(const Buttons& in);
  void draw_use_window(Canvas& c) const;     // what to do with the part
  // How it looks (timeline_draw.inc): the simple bar and the lanes, on the page's tab, over the full picture (Y) or in
  // the results screen's big window (highlights.cpp).
  struct Life { static constexpr int kOn = -2; int32_t start = 0, end = 0; int left = 0, by = kOn; float damage = 0; };   // by: who took it, -1 nobody
  std::vector<Life> lives_[4];
  void find_lives();
  float percent_at(int port, int32_t frame) const;
  struct TimelineArt;
  mutable std::vector<Texture> timeline_art_;
  mutable bool timeline_art_ready_ = false;
  void load_timeline_art(Canvas& c) const;
  void draw_timeline_page(Canvas& c) const;
  bool timeline_full_ = false;               // the match over the whole picture, the timeline on it
  // On their way (0 to 1): the full picture, the simple bar (against the lanes), the timeline lit (it dims while the match
  // plays and nothing is pressed).
  float timeline_big_ = 0, timeline_simp_ = 1, timeline_light_ = 1;
  double timeline_pressed_ = -100;
  bool timeline_can_fill() const { return replay_tab_ == 3 && preview_ok_ && !(env_.live && !live_); }
  float timeline_big() const;
  bool timeline_results_ = false;    // it is the results screen's: narrower, the game draws its buttons
  bool timeline_kept_ = true;        // timeline_simple as the settings file has it
  std::string practice_refusal_;     // the results screen's: why the game can't go to Training CE from there
  mutable Texture timeline_card_;    // its cards' frame, for the window's
  void results_message(Canvas& c, float y, float alpha) const;   // its top at y
  mutable float lean_ = 1;           // the letters' lean: the results screen's stand upright
public:
  bool timeline_busy() const { return cut_ || use_ || timeline_full_; }   // for the offline check
private:
  // The timeline playing (A plays and pauses): from frame timeline_from_ at time timeline_since_.
  bool timeline_playing_ = false;
  int32_t timeline_from_ = 0;
  double timeline_since_ = 0;
  // The frame the timeline shows: the cursor, or where the playing has got to (held at the end).
  int32_t timeline_now() const;
  std::string replay_message_;       // "Saved ...", shown a few seconds
  std::string list_message_;         // the replay list's: what Y did, shown a few seconds in the description
  double list_message_time_ = -100;
  void play_logged(const std::string& path, bool on_list);
  double replay_message_time_ = -10;
  void build_replays_page(Page& p);
  void build_folder_page(Page& p);
  void take_replays(Page& p);
  void load_stars();
  void save_stars() const;
  void open_replay(size_t index);
  void open_replay(const replay::Summary& known);   // its page, on it; what is known of it stays when it can't be read
  void reset_timeline();
  void load_portraits(Canvas& c) const;
  Outcome update_replay(const Buttons& in);
  void draw_replay(Canvas& c) const;
  // The replay page's two fighters, loaded from the disc when it opens (drawn posed in their panels).
  mutable std::unique_ptr<FighterModel> portraits_[2];
  mutable std::unique_ptr<FighterModel> partners_[2];   // Nana beside Popo
  mutable bool portraits_dirty_ = false, portraits_marked_ = false;
  mutable Canvas::Mark portraits_mark_;
  mutable VersusScene versus_;                      // the classic mode versus screen: camera, lights, places
  mutable int portrait_character_[2] = {-1, -1};
  mutable std::vector<PortraitTweak> portrait_tweaks_;   // portraits.ini, read when a replay's fighters load
  mutable float portrait_head_[2][3] = {};          // where the panel centres: the final pose's head
  mutable double portraits_since_ = 0;              // when they loaded: the intro pose plays from there
  mutable float portrait_box_[2][6] = {{1, 0, 0, 0, 0, 0}, {1, 0, 0, 0, 0, 0}};   // lo xyz, hi xyz (lo.x > hi.x: not yet)
  void draw_portrait(Canvas& c, size_t side, float x0, float y0, float x1, float y1) const;
  // The match in the middle window: the stage, every fighter posed from the replay's frames, seen
  // by the game's camera (worked out for every frame when the replay opens). It plays on a loop;
  // on the Timeline tab it shows the frame under the cursor.
  struct PreviewFighter {
    int port = 0, follower = 0, kind = -1;        // kind: the internal character it shows
    std::unique_ptr<FighterModel> model;
    float box[6] = {};
  };
  mutable StageModel preview_stage_;
  mutable std::vector<PreviewFighter> preview_fighters_;
  mutable replay::Frames preview_frames_;
  mutable std::vector<MatchCamera::View> preview_views_;   // index frame - first
  mutable bool preview_ok_ = false;
  // The game's effects over the match (effects.h), stepped with the frame shown: hit sparks where
  // the replay's hits landed (hit_detect.h), the fighters' own (their scripts' effects, the
  // specials', the sword trail) and the items their specials make (Fox's blaster and lasers...).
  mutable EffectWorld preview_effects_;
  // The match's HUD over it all (match_hud.h): the damage, the stocks, the time left.
  mutable MatchHud preview_hud_;
  void place_tags(int32_t frame) const;
  mutable std::string preview_path_;                 // the replay it shows
  mutable std::string preview_want_;                 // the replay list's highlighted replay, and since when
  mutable double preview_want_since_ = 0, preview_since_ = 0;
  void load_preview(Canvas& c, const replay::Summary& r) const;
  // After the frames are in: the stage, the fighters (`live`: every character the game start names, as the
  // match's frames are still to come), the camera, the HUD.
  void load_preview_match(Canvas& c, const replay::Summary& r, bool live) const;
  bool load_preview_models(Canvas& c, const replay::Summary& r, bool live) const;
  void finish_preview_match(Canvas& c, const replay::Summary& r, bool live) const;
  // The camera worked out on to `last` (a step a frame from where it stopped).
  void preview_camera_to(int32_t last) const;
  void shake_view(size_t i, const std::vector<std::pair<int32_t, int>>& quakes) const;
  FighterLookup preview_lookup() const;
  bool load_preview_effects(Canvas& c, const FighterFiles& files) const;
  mutable MatchCamera preview_cam_;
  mutable std::vector<int> preview_cam_action_;   // each subject's action the frame before
  // The room's match as it is played, in a window (solo practice).
  mutable std::unique_ptr<replay::LiveFrames> live_;
  mutable bool live_loaded_ = false;
  mutable int32_t live_shown_ = INT32_MIN;
  mutable int32_t heard_frame_ = INT32_MIN;   // the frame last told to env_.heard
  void hear_preview(int32_t frame) const;
  mutable Canvas::Mark live_mark_;
  // The models' loading (live_step). Joined when the menu goes (declared after what it loads, so it goes first).
  struct JoiningThread {
    std::thread t;
    ~JoiningThread() { if (t.joinable()) t.join(); }
    bool joinable() const { return t.joinable(); }
    void join() { t.join(); }
    JoiningThread& operator=(std::thread&& o) { t = std::move(o); return *this; }
  };
  mutable JoiningThread live_loader_;
  mutable std::atomic<bool> live_loading_{false};
  mutable bool live_models_ok_ = false;
public:
  // Waits for the models' loading, if it runs (before anything else uses the canvas's memory, and before the menu
  // is destroyed).
  void live_join() const;
  // A room's match in a window (solo practice): a new game of it (forgets the old one), and its stream's bytes as they
  // come. Not with the menu's own pages: the preview's members are this match's.
  void live_reset(Canvas& c) const;
  void live_feed(const uint8_t* bytes, size_t size) const;
  // Its models again (another drawing took their memory: the in-game menu); the frames are kept.
  void live_reload(Canvas& c) const;
  // The match a frame on (false: nothing to show yet), then its picture. live_window: for a
  // window at the top right smaller than the shadows' pictures, `solid` (0-1) over the game's own picture; `under`: an
  // RGBA8 picture of kLiveUnder x kLiveUnder. `whole`: a 640x480 one for a window of any size, while solid is below 1.
  bool live_step(Canvas& c) const;
  static constexpr int kLiveUnder = 256;
  void live_window(Canvas& c, float x0, float y0, float x1, float y1, float solid, const Texture& under, const Texture* whole = nullptr) const;
  const replay::Summary* live_summary() const { return live_ && live_->started() ? &live_->summary() : nullptr; }
  // The practice notice over the game (lobby_practice.h; launcher_host.cpp notice_*): only its own pictures loaded.
  bool notice_load(Canvas& c);
  // With it, the room between its matches (lobby_spectate_draw.inc): room_load after notice_load, spectate_tick for each
  // 60th, room_draw from window_draw.
  bool room_load(Canvas& c);
  // The window at the top right: the room's match (`live`: live_step gave one), the notice, or one turning into the other.
  void window_draw(Canvas& c, const practice::Window& w, float hold, const std::string& buttons, bool live, const spectate::Room* room = nullptr) const;
  // "Syncing" in the middle of the screen while an online event's pads are held (open 0-9, t frames since it began).
  void sync_draw(Canvas& c, int open, int t) const;
  // A room's match that has not connected yet, over the stage select (launcher_host.h LinkWindow). link_load: the
  // stock icons, once.
  void link_load(Canvas& c);
  void link_draw(Canvas& c, const LinkWindow& w) const;
  bool link_icons_ = false;
  // Over the room's character select (docs/lobby-ports-2026-12-23.md): profile_*, the lobby's own profile maker for one
  // controller (tick: a 60th on, false once it is closed); queue_draw: a guest's word about the line (open 0-10).
  void select_load(Canvas& c) { link_load(c); load_css_portraits(c); }   // after notice_load
  void profile_open(int controller, int local);
  bool profile_tick(const Buttons& in);
  void profile_draw(Canvas& c) const;
  void profile_close();
  bool profile_types() const;
  void queue_draw(Canvas& c, const std::string& a, const std::string& b, int open) const;
  int profile_ctrl_ = -1, profile_dark_ = 0;   // whose it is; how dark the select is behind it, 0-9
  // Spectating a room in a window over the lobby (lobby_spectate_draw.inc): spectate_load, its pictures and the lobby's
  // page as the player left it; spectate_see, the game's finished picture taken as what the window shows (the picture is
  // black after); spectate_tick, a 60th on; spectate_draw, all of it over a black picture; spectate_forget, another match.
  // Over the room's select instead: that is behind it (spectate_behind, the game's finished picture of it, kept).
  bool spectate_load(Canvas& c, bool over_select = false);
  void spectate_behind(Canvas& c);
  void spectate_forget();
  void spectate_see(Canvas& c, int32_t frame);
  void spectate_clear(Canvas& c) const { if (spectate_.aside) c.copy_picture(0, 0, 640, 480, spectate_.aside, true); }   // the picture black, its depth far
  void spectate_tick(Canvas& c, const spectate::Room& r);
  void spectate_draw(Canvas& c, const spectate::Show& s, const spectate::Room& r, const std::vector<spectate::Death>& deaths, const std::string& train) const;
  void spectate_black(Canvas& c, float a) const;
  // The lobby's page as Y left it, for the window and for coming back to it (lobby_return: they closed the window).
  static inline std::unique_ptr<LobbyUi> lobby_left_;
  static inline bool lobby_return_ = false;
  bool live_ended() const { return live_ && live_->ended() && live_shown_ >= live_->frames().last; }
  // The results screen's highlights (highlights.cpp): the finished match's stream loaded whole, its models too, and the
  // KOs to show in `list` (false: none, or it can't be drawn). On a thread of its own: nothing else of this menu is
  // used until it is done. Then any frame of the match in a window, at a brightness (0 black).
  bool highlights_load(Canvas& c, const std::vector<uint8_t>& stream, std::vector<Highlight>& list, const std::vector<replay::Combo>& combos);
  void highlights_seek(int32_t frame) const;   // gets a far frame ready (up to some 80 ms: not on the game's thread)
  void highlights_draw(Canvas& c, float x0, float y0, float x1, float y1, int32_t frame, float bright) const;
  // Training CE's event menu: an event's recorded example (event_clip.cpp), loaded on a thread of its own, then any of its
  // frames in the menu's television. The match's picture alone: no tags, damage or clock. highlights_seek: a far frame.
  bool clip_load(Canvas& c, const EventClip& clip);
  void clip_draw(Canvas& c, float x0, float y0, float x1, float y1, const EventClip& clip, int32_t frame, float bright) const;
  // The big window's tabs there. results_match: its statistics (null: none), once after highlights_load; results_file:
  // the replay's file (empty: not written yet) and why Training CE can't be gone to now (empty: it can).
  // timeline_open: at a KO or combo shown. timeline_step: a frame's presses; `back` when B leaves the tab; Play: the game goes to
  // Training CE. results_tick: a frame's time (`waits`: the picture isn't ready, so the playing waits for it).
  void results_match(const replay::Stats* stats);
  void results_file(const std::string& path, const std::string& practice);
  void results_tick(bool waits);
  void results_say(const std::string& message) { replay_message_ = message; replay_message_time_ = time_; }
  void timeline_open(int by, int who, int32_t ko);
  void timeline_close();
  Outcome timeline_step(const Buttons& in, bool* back);
  int32_t timeline_frame() const { return timeline_now(); }
  bool timeline_playing() const { return timeline_playing_; }
  bool timeline_cut() const { return cut_; }
  bool timeline_use() const { return use_; }
  int timeline_zoom() const { return timeline_zoom_; }
  // The match at `frame`, or `held` (its picture kept while a far frame is made ready; null: black) with the lanes under
  // it. `keep`: the picture drawn is kept there. `card`: the results screen's own card frame.
  static constexpr int kHeldW = 340, kHeldH = 256;
  void timeline_draw(Canvas& c, int32_t frame, bool ready, const Texture* held, const Texture* keep, const Texture& card,
                     float alpha) const;
  // The replay page's picture for the last tab: what it needs from the disc (on a thread), drawn once and kept (the
  // game's picture is put back from `under`), and the tab's inside.
  void results_page_load(Canvas& c);
  void results_page_picture(Canvas& c, const Texture& into, const Texture& under) const;
  void results_page_draw(Canvas& c, const Texture& page, float alpha) const;
private:
  bool clip_only_ = false;
  const EventClip* clip_ = nullptr;
  Archive clip_pole_archive_;
  std::unique_ptr<HsdModel> clip_poles_;
  void clip_lava(int32_t frame) const;
  void clip_poles(Canvas& c, const View3D& view, int32_t frame) const;
  mutable float clip_zoom_[3] = {1, 0.5f, 0.5f};   // how much larger, and around where in the picture
  mutable Texture highlights_under_;   // the game's picture where the shadows' are drawn
  // `clip` (x0, y0, x1, y1), when given: only that part of the picture is shown (the list's window).
  void draw_preview_match(Canvas& c, float x0, float y0, float w, float h, const float* clip = nullptr) const;
  // The magnifying glass (ifMagnify_802FBBDC): each fighter whose camera point is off the screen,
  // rendered into its 64x64 picture for the HUD's bubble.
  void draw_magnifiers(Canvas& c, const View3D& view, const MatchCamera::View& cv, int32_t frame,
                       const std::vector<const PreviewFighter*>& shown, float x0, float y0) const;
  // Each port's fighter off the screen as the last frame drawn found it (Fighter x221F 0x80, set as
  // the fighter is drawn: the magnifier's camera, drawn before the fighters, goes by the frame before's).
  struct MagnifyPrev { int32_t frame = INT32_MIN; bool off = false, before = false; };
  mutable MagnifyPrev magnify_prev_[4];
  // The fighters' shadows (lbShadow_8000F38C): a picture each, drawn every frame before the stage.
  // They are drawn at the top left of the picture before anything else of the frame (prepare_preview,
  // from draw: the preview may be smaller than a shadow's picture), for the frame the preview shows.
  static constexpr int kShadowSize = 256;   // HSD_ShadowSetSize(0x100, 0x100)
  mutable Texture shadow_image_[4];
  void draw_shadows(Canvas& c, int32_t frame, const std::vector<const PreviewFighter*>& shown, int x, int y,
                    std::vector<Shadow3D>& out) const;
  void live_paint(Canvas& c, float x0, float y0, float x1, float y1) const;
  // The window's: the game's picture under it, and its tab's words (the ones shown, the ones before, a spare: the
  // GX thread may still draw the last frame's).
  Texture window_under_, window_whole_;
  struct WindowLabel { std::string text; Texture picture; float width = 0; };
  mutable WindowLabel window_labels_[3];
  mutable int window_label_next_ = 0;
  const WindowLabel* window_label(Canvas& c, const std::string& text) const;
  // The spectate window's: the game's picture, its edges (and one way of them), small ones of the match for its timeline
  // (every `every` frames), READY's band and letters, how long each port has had its character and been ready.
  struct SpectateArt {
    static constexpr int kShots = 64;
    Texture behind, picture, edges, aside, small_shot, band, ready, letters[4], shot[kShots];
    int32_t at[kShots] = {}, every = 240;
    int shots = 0;
    bool seen = false, over_select = false, behind_in = false;
    struct Pick { int is = -1, picked = 0, ready = 0, costume = 0; bool own = false; uint64_t key = 0; } pick[6];
    uint32_t finish = 0;                         // the victory's portraits: which match's, and each player's as own and costume
    Texture fin[4];
    bool fin_own[4] = {};
    int fin_costume[4] = {};
    Texture own[6];   // each port's own portrait (Pick::own), written anew when it changes
  };
  SpectateArt spectate_;
  void room_art(Canvas& c);   // everyone's pick and READY's band and letters, for either window
  void room_draw(Canvas& c, const practice::Window& w, const spectate::Room& r, float x0, float y0, float x1, float y1) const;
  void room_hints(Canvas& c, const practice::Window& w, const spectate::Room& r) const;
  const Texture* spectate_small(int32_t frame) const;
  // The preview's frame: what it shows now (the timeline's frame, or the match on a loop).
  int32_t preview_frame() const;
  // The frame's preparation: the effects stepped to it, the fighters posed for it, their shadows'
  // pictures. Done by prepare_preview at the start of the frame when the preview was shown the frame
  // before; otherwise by draw_preview_match itself, with the shadows only if they fit inside it.
  void pose_preview(int32_t frame, std::vector<const PreviewFighter*>& shown) const;
  void prepare_preview(Canvas& c) const;
  mutable bool preview_shown_ = false;            // drawn in the frame before
  mutable int32_t prepared_frame_ = INT32_MIN;    // prepare_preview's frame this frame, else INT32_MIN
  mutable std::vector<const PreviewFighter*> prepared_shown_;
  mutable std::vector<Shadow3D> prepared_shadows_;
  int replay_row(const Page& p) const;
  void draw_list_match(Canvas& c, const Page& p, float x0, float y0, float x1, float y1) const;
};

// The settings that need the renderer created again (and so a restart of the program) when changed.
std::string restart_key(const app::Settings& s);
// Every setting, to tell whether anything changed.
std::string settings_key(const app::Settings& s);

}  // namespace launcher
