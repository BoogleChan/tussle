// Cosmetics > Audio (docs/cosmetics-audio-2026-12-22.md), part of launcher.cpp: the pages of the player's own songs.
// Audio > Music > My songs > a song, the windows for adding a file (Windows' file window, a file dropped on the game,
// the import folder), and the bar while a song is made. The songs themselves: runtime/cosmetics_audio/library.h.
// Laid out as the agreed mockup (mockups/cosmetics-audio/), whose coordinates are this menu's.
// SPDX-License-Identifier: GPL-2.0-or-later

namespace {
namespace alib = cosmetics_audio::library;

std::string aud_time(double seconds) {
  const int s = (int)std::max(0.0, seconds);
  char text[16];
  std::snprintf(text, sizeof text, "%d:%02d", s / 60, s % 60);
  return text;
}
// "Cut the end"'s steps, in tenths of a second: fine at first, then coarser.
const std::vector<int>& aud_cuts() {
  static const std::vector<int> v = [] {
    std::vector<int> c;
    for (int t = 0; t <= 20; ++t) c.push_back(t);
    for (int t = 25; t <= 100; t += 5) c.push_back(t);
    for (int t = 110; t <= alib::kCutMost; t += 10) c.push_back(t);
    return c;
  }();
  return v;
}
std::string aud_cut_name(int tenths) {
  if (!tenths) return "None";
  char text[16];
  if (tenths % 10) std::snprintf(text, sizeof text, "%d.%d s", tenths / 10, tenths % 10);
  else std::snprintf(text, sizeof text, "%d s", tenths / 10);
  return text;
}
namespace alists = cosmetics_audio::lists;
namespace asfx = cosmetics_audio::sfx;
// A stage's list as the pages show it: without the songs that are gone.
alists::List aud_entries(int stage, bool held) {
  alists::List l = alists::get(stage, held);
  l.erase(std::remove_if(l.begin(), l.end(), [](const alists::Entry& e) { alib::Song s; return !e.song.empty() && !alib::find(e.song, s); }), l.end());
  return l;
}
std::string aud_entry_name(const alists::Entry& e, int list = 0) {
  if (e.song.empty() && list == alists::kMenu) return e.game == 1 ? "Menu 2" : "Menu 1";
  if (e.song.empty() && list == alists::kLobby) return "The game's music";
  if (e.song.empty() && list == alists::kResults) return "No music";
  if (e.song.empty() && alists::is_victory(list)) return "Victory theme";
  if (e.song.empty() && alists::is_credits(list)) return "Credits song";
  if (e.song.empty()) return e.game == 1 ? "Alternate track" : "Main track";
  alib::Song s;
  return alib::find(e.song, s) ? s.name : std::string("?");
}
// A list page's rows: the list's own songs; on a stage's list then its series' songs (changed in the series' own list),
// the row "Series songs", and last "Add a song". The shares are over all the songs.
struct AudRows {
  alists::List own, all;   // all: own, then the series' that roll with it
  int series = -1;         // the stage's series; -1 on a series' own list
  bool on = false;         // the stage's "Series songs"
  int toggle() const { return series >= 0 ? (int)all.size() : -1; }
  int add() const { return (int)all.size() + (series >= 0 ? 1 : 0); }
  int count() const { return add() + 1; }
};
AudRows aud_rows(int stage, bool held) {
  AudRows r;
  r.own = aud_entries(stage, held);
  r.all = r.own;
  if (alists::is_series(stage)) return r;
  r.series = alists::series_of(stage);
  r.on = alists::series_on(stage);
  for (const alists::Entry& e : alists::series_part(stage)) {
    alib::Song s;
    bool have = !alib::find(e.song, s);
    for (const alists::Entry& o : r.own) have = have || o.song == e.song;
    if (!have) r.all.push_back(e);
  }
  return r;
}
// The fighters as the mockup lists them (the character select's order), by the game's number for each.
constexpr struct { const char* name; int ckind; } kAudFighters[] = {
    {"Dr. Mario", 22}, {"Mario", 8}, {"Luigi", 7}, {"Bowser", 5}, {"Peach", 12}, {"Yoshi", 17}, {"Donkey Kong", 1},
    {"Captain Falcon", 0}, {"Ganondorf", 25}, {"Falco", 20}, {"Fox", 2}, {"Ness", 11}, {"Ice Climbers", 14}, {"Kirby", 4},
    {"Samus", 16}, {"Zelda", 18}, {"Link", 6}, {"Young Link", 21}, {"Pichu", 24}, {"Pikachu", 13}, {"Jigglypuff", 15},
    {"Mewtwo", 10}, {"Mr. Game & Watch", 3}, {"Marth", 9}, {"Roy", 23},
};
const char* aud_fighter_name(int ckind) {
  for (const auto& f : kAudFighters) if (f.ckind == ckind) return f.name;
  return "";
}
std::string aud_sfx_group_name(int group) {
  return group == asfx::kAnnouncer ? "Announcer" : group == asfx::kMenus ? "Menus" : aud_fighter_name(group);
}
// When a change to a sound is heard: its bank is read as it loads, and some are loaded once, as the game starts.
const char* aud_sfx_when(int id) {
  const int bank = id / 10000;
  return bank == 0 || bank == 1 || bank == 51 || bank == 54 ? "It is heard the next time the game starts." : "It is heard the next time its sounds load: the next match or menu.";
}
constexpr int kAudListRows = 8, kAudPickRows = 7;
std::string aud_loop_text(const alib::Song& s) {
  if (s.stale) return s.loop ? "On" : "Off";   // (its times are the written song's: not yet)
  if (s.loop_at == alib::kNoLoop) return "Off";
  return aud_time(s.loop_at / 32000.0) + " to " + aud_time(s.samples / 32000.0);
}
}  // namespace

void Menu::audio_count_fresh() {
  aud_fresh_ = 0;
  aud_fresh_names_.clear();
  for (const alib::Waiting& w : alib::waiting())
    if (w.fresh) {
      if (aud_fresh_ < 3) aud_fresh_names_ += (aud_fresh_ ? ", " : "") + w.name;
      ++aud_fresh_;
    }
  if (aud_fresh_ > 3) aud_fresh_names_ += "...";
}

// The disc's sounds, read the first time a Sound effects page opens.
bool Menu::audio_sfx_ready() {
  if (!aud_sfx_tried_) {
    aud_sfx_tried_ = true;
    asfx::Read read = env_.audio.disc_plain;
    if (!read && env_.disc_file) read = [this](const std::string& path, std::vector<uint8_t>& out) { return env_.disc_file(path.c_str(), out); };
    if (read) asfx::open_disc(std::move(read), settings_.voices != 1);
  }
  return asfx::ready();
}
// The open sound made again from its song with these settings (a song given: that one).
void Menu::audio_sfx_set(int start, int volume, const std::string& song) {
  asfx::Mine m;
  const bool had = asfx::mine(aud_sfx_id_, m);
  m.id = aud_sfx_id_;
  if (!song.empty()) { m.song = song; m.start = 0; m.volume = 0; }
  else { m.start = start; m.volume = volume; }
  alib::Song s;
  const std::string path = alib::find(m.song, s) && !s.stale ? alib::hps_path(m.song) : std::string();
  std::string why;
  if (path.empty()) why = "Its changes are not written yet: play it once in My songs.";
  else { m.song_name = s.name; asfx::set(m, path, &why); }
  if (!why.empty()) { aud_note_ = why; if (env_.sound) env_.sound(kSoundError); return; }
  if (env_.audio.sfx_changed) env_.audio.sfx_changed();
  aud_note_ = !song.empty() || !had ? std::string("Set. ") + aud_sfx_when(aud_sfx_id_) : std::string();
  (void)had;
}

void Menu::audio_stop() {
  aud_play_wanted_ = false;
  if (aud_playing_.empty()) return;
  aud_playing_.clear();
  if (env_.audio.play) env_.audio.play("");
}

// The Audio pages' rows, made again whenever one opens or the songs change.
void Menu::build_audio_page(Page& p, int page) {
  aud_built_ = alib::generation();
  aud_lists_built_ = alists::generation();
  aud_sfx_built_ = asfx::generation();
  p.items.clear();
  auto link = [&](std::string label, std::string description, std::function<void()> go, std::function<std::string()> value, int opens = -1) {
    Item i;
    i.link = opens;   // (an Action's: only the arrow on its row)
    i.kind = Item::Action; i.label = std::move(label); i.description = std::move(description); i.value = std::move(value);
    i.act = [go = std::move(go)] { go(); return Outcome::None; };
    p.items.push_back(std::move(i));
  };
  auto open_add = [this] { aud_win_ = kAudAdd; aud_win_sel_ = 0; aud_win_note_.clear(); audio_count_fresh(); };
  if (page == aud_page_) {
    audio_count_fresh();
    link("Music", "Your songs. The lists of songs for each stage, the menu, the lobby and the results screen come next.", [this] { enter(aud_music_page_); }, {}, aud_music_page_);
    link("Sound effects", "Your own sounds in place of the game's: fighters' voices, the announcer, the menus.", [this] { enter(aud_sfx_page_); }, {}, aud_sfx_page_);
    link("Add a file", "A song or a sound from this PC: WAV, MP3, OGG, FLAC, HPS, BRSTM, BCSTM, BFSTM, NUS3AUDIO or LOPUS. It is turned into the game's own format.", open_add, {});
    link("Import folder", "Files put in the cosmetics/import folder show up here. For setups with no mouse or keyboard.",
         [this] { aud_win_ = kAudFolder; aud_win_sel_ = 0; audio_count_fresh(); }, [this] { return aud_fresh_ ? std::to_string(aud_fresh_) + " new" : std::string(); });
  } else if (page == aud_sfx_page_) {
    const bool ok = &p == pages_[page_].get() ? audio_sfx_ready() : asfx::ready();
    const auto open = [this](int group) {
      if (!audio_sfx_ready()) { aud_note_ = "The game's sounds could not be read from the disc."; if (env_.sound) env_.sound(kSoundError); return; }
      if (aud_sfx_group_ != group) pages_[aud_sfx_list_page_]->cursor = pages_[aud_sfx_list_page_]->scroll = 0;
      aud_sfx_group_ = group; pages_[aud_sfx_list_page_]->parent = group < 100 ? aud_sfx_fighters_page_ : aud_sfx_page_; enter(aud_sfx_list_page_);
    };
    link("Fighters", "Each fighter's voice and the sounds of their moves.", [this] { enter(aud_sfx_fighters_page_); }, {}, aud_sfx_fighters_page_);
    link("Announcer", "The names, \"Ready\", \"GO!\", \"GAME!\", the player numbers and the rest of what the announcer says.", [open] { open(asfx::kAnnouncer); },
         [ok] { return ok ? std::to_string(asfx::count(asfx::kAnnouncer)) : std::string(); }, aud_sfx_list_page_);
    link("Menus", "The cursor, select, back and error sounds, and the character select's.", [open] { open(asfx::kMenus); },
         [ok] { return ok ? std::to_string(asfx::count(asfx::kMenus)) : std::string(); }, aud_sfx_list_page_);
    link("Hits and items", "The sounds every fighter shares. Later.", [] {}, {});
    p.items.back().locked = [] { return std::string("Later"); };
    link("Sound packs", "A folder of sounds added in one go, each file named for the sound it replaces. Later.", [] {}, {});
    p.items.back().locked = [] { return std::string("Later"); };
  } else if (page == aud_sfx_fighters_page_) {
    for (const auto& f : kAudFighters) {
      const size_t n = asfx::count(f.ckind);
      link(f.name, std::string(f.name) + "'s sounds. " + (n ? std::to_string(n) + " replaced." : "None replaced."),
           [this, k = f.ckind] {
             if (!audio_sfx_ready()) { aud_note_ = "The game's sounds could not be read from the disc."; if (env_.sound) env_.sound(kSoundError); return; }
             if (aud_sfx_group_ != k) pages_[aud_sfx_list_page_]->cursor = pages_[aud_sfx_list_page_]->scroll = 0;
             aud_sfx_group_ = k; pages_[aud_sfx_list_page_]->parent = aud_sfx_fighters_page_; enter(aud_sfx_list_page_);
           }, [n] { return n ? std::to_string(n) : std::string(); }, aud_sfx_list_page_);
      if (f.ckind == aud_sfx_group_ && &p != pages_[page_].get()) p.cursor = (int)p.items.size() - 1;
    }
  } else if (page == aud_sfx_list_page_) {
    p.title = aud_sfx_group_name(aud_sfx_group_);
    if (&p == pages_[page_].get())
      for (const asfx::Info& i : asfx::group(aud_sfx_group_)) {
        asfx::Mine m;
        const bool mine = asfx::mine(i.id, m);
        link(i.label, mine ? "Replaced with " + m.song_name + "." : i.loops ? "The game's own sound. It loops, so it cannot be replaced yet." : "The game's own sound.",
             [this, id = i.id] { if (id != aud_sfx_id_) pages_[aud_sfx_sound_page_]->cursor = 0; aud_sfx_id_ = id; enter(aud_sfx_sound_page_); },
             [mine] { return std::string(mine ? "Yours" : ""); }, aud_sfx_sound_page_);
        if (i.id == aud_sfx_id_) p.cursor = std::min(p.cursor, (int)p.items.size() - 1);
      }
  } else if (page == aud_sfx_sound_page_) {
    asfx::Info i;
    if (&p == pages_[page_].get() && asfx::info(aud_sfx_id_, i)) {
      p.title = i.label;
      asfx::Mine m;
      const bool mine = asfx::mine(i.id, m);
      char len[24];
      std::snprintf(len, sizeof len, "%.1f s", (double)i.samples / (double)std::max<uint32_t>(1, i.rate));
      const auto hear = [this](bool own) {
        const auto pcm = own ? asfx::hear_mine(aud_sfx_id_) : asfx::hear_game(aud_sfx_id_);
        if (pcm && env_.audio.play_sound) env_.audio.play_sound(pcm, 0, pcm->size() / 2, SIZE_MAX);
        else { aud_note_ = "It could not be read."; if (env_.sound) env_.sound(kSoundError); }
      };
      link("Hear the game's", std::string("The sound as it is on your disc. It is ") + len + " long" + (i.also ? ", and " + std::to_string(i.also) + " more of the game's sounds play it too (the big and small fighter's)." : "."), [hear] { hear(false); }, {});
      link("Your sound", mine ? "A: choose another of your songs." : "A: choose one of your songs. Add the file first in Audio, Add a file. It is cut to the game sound's length.",
           [this, loops = i.loops] {
             if (loops) { aud_note_ = "This sound loops in the game. A looping sound cannot be replaced yet."; if (env_.sound) env_.sound(kSoundError); }
             else if (!alib::count()) { aud_note_ = "You have no songs yet: add a file in Audio, Add a file."; if (env_.sound) env_.sound(kSoundError); }
             else { aud_win_ = kAudPickSfx; aud_win_sel_ = 0; if (env_.sound) env_.sound(kSoundSelect); }
           }, [mine, name = m.song_name] { return mine ? name : std::string("None"); });
      if (mine) {
        link("Hear yours", "Your sound as the game will play it: at the game sound's length.", [hear] { hear(true); }, {});
        char at[24], vol[24];
        std::snprintf(at, sizeof at, "%.1f s", m.start / 10.0);
        std::snprintf(vol, sizeof vol, "%s%d dB", m.volume > 0 ? "+" : "", m.volume);
        link("Start at", std::string("Where in your song the sound starts. The game's sound is ") + len + " long; yours plays for that long from here. Left and Right change it.", [] {}, [s = std::string(at)] { return s; });
        link("Volume", "Louder or quieter. Left and Right change it.", [] {}, [s = std::string(vol)] { return s; });
        link("Take yours out", "Go back to the game's own sound.", [this] {
               asfx::remove(aud_sfx_id_);
               if (env_.audio.sfx_changed) env_.audio.sfx_changed();
               pages_[aud_sfx_sound_page_]->cursor = 1;
               aud_note_ = std::string("The game's own sound is back. ") + aud_sfx_when(aud_sfx_id_);
             }, {});
      }
    }
  } else if (page == aud_music_page_) {
    link("My songs", "Every song you have added. Set its loop, its volume, and hear it.", [this] { enter(aud_songs_page_); }, [] { return std::to_string(alib::count()); }, aud_songs_page_);
    link("Stages", "The songs each stage can play, and how likely each one is. Each stage has a second list for when L or R is held as it loads.", [this] { enter(aud_stages_page_); }, {}, aud_stages_page_);
    link("Series", "Songs for every stage of a series at once. A stage plays them beside its own.", [this] { enter(aud_series_page_); }, {}, aud_series_page_);
    link("Menu", "The songs the menus can play.", [this] {
           if (aud_stage_ != alists::kMenu) pages_[aud_list_page_]->cursor = pages_[aud_list_page_]->scroll = 0;
           aud_stage_ = alists::kMenu; aud_held_ = false; pages_[aud_list_page_]->parent = aud_music_page_; enter(aud_list_page_); },
         [] { return std::to_string(aud_entries(alists::kMenu, false).size()); }, aud_list_page_);
    link("Lobby", "The songs the online lobby can play. A lobby whose owner chose its music plays that instead.", [this] {
           if (aud_stage_ != alists::kLobby) pages_[aud_list_page_]->cursor = pages_[aud_list_page_]->scroll = 0;
           aud_stage_ = alists::kLobby; aud_held_ = false; pages_[aud_list_page_]->parent = aud_music_page_; enter(aud_list_page_); },
         [] { return std::to_string(aud_entries(alists::kLobby, false).size()); }, aud_list_page_);
    link("Results", "The songs the results screen can play, after the winner's victory theme.", [this] {
           if (aud_stage_ != alists::kResults) pages_[aud_list_page_]->cursor = pages_[aud_list_page_]->scroll = 0;
           aud_stage_ = alists::kResults; aud_held_ = false; pages_[aud_list_page_]->parent = aud_music_page_; enter(aud_list_page_); },
         [] { return std::to_string(aud_entries(alists::kResults, false).size()); }, aud_list_page_);
    link("Fighters", "The songs each fighter can win to, and the song of their credits.", [this] { enter(aud_fighters_page_); }, {}, aud_fighters_page_);
    link("Song name", "On: the song's name shows for a few seconds as a match starts. A shows what it looks like; Left and Right turn it on or off.",
         [this] { aud_np_at_ = time_; }, [] { return std::string(alists::song_name_on() ? "On" : "Off"); });
  } else if (page == aud_fighters_page_) {
    for (const auto& f : kAudFighters) {
      link(f.name, std::string(f.name) + "'s victory theme and credits song.",
           [this, k = f.ckind] { if (k != aud_fighter_) pages_[aud_fighter_page_]->cursor = 0; aud_fighter_ = k; enter(aud_fighter_page_); }, {}, aud_fighter_page_);
      if (f.ckind == aud_fighter_ && &p != pages_[page_].get()) p.cursor = (int)p.items.size() - 1;
    }
  } else if (page == aud_fighter_page_) {
    const std::string name = aud_fighter_name(aud_fighter_);
    p.title = name;
    const auto open = [this](int id) {
      if (aud_stage_ != id) pages_[aud_list_page_]->cursor = pages_[aud_list_page_]->scroll = 0;
      aud_stage_ = id; aud_held_ = false; pages_[aud_list_page_]->parent = aud_fighter_page_; enter(aud_list_page_);
    };
    const int victory = alists::kVictoryBase + aud_fighter_, credits = alists::kCreditsBase + aud_fighter_;
    link("Victory theme", "The songs " + name + " can win to. They play once, without a loop.", [open, victory] { open(victory); },
         [victory] { return std::to_string(aud_entries(victory, false).size()); }, aud_list_page_);
    link("Credits song", "The songs that can play over the credits after " + name + " clears a 1-player mode.", [open, credits] { open(credits); },
         [credits] { return std::to_string(aud_entries(credits, false).size()); }, aud_list_page_);
  } else if (page == aud_series_page_) {
    for (int s = 0; s < alists::kSeries; ++s) {
      const int id = alists::kSeriesBase + s;
      const size_t n = aud_entries(id, false).size();
      std::string stages;
      for (const StageName& st : kStages) if (alists::series_of(st.id) == s) stages += (stages.empty() ? "" : ", ") + std::string(st.name);
      link(alists::series_name(s), std::string("Songs every ") + alists::series_name(s) + " stage can play: " + stages + ".",
           [this, id] { if (id != aud_stage_) pages_[aud_list_page_]->cursor = pages_[aud_list_page_]->scroll = 0; aud_stage_ = id; aud_held_ = false; pages_[aud_list_page_]->parent = aud_series_page_; enter(aud_list_page_); },
           [n] { return std::to_string(n); }, aud_list_page_);
      if (id == aud_stage_ && &p != pages_[page_].get()) p.cursor = (int)p.items.size() - 1;
    }
  } else if (page == aud_stages_page_) {
    for (const StageName& s : kStages) {
      if (!cosmetics_audio::stage_songs(s.id)) continue;
      const size_t n = aud_rows(s.id, false).all.size();
      link(s.name, std::to_string(n) + (n == 1 ? " song can play here." : " songs can play here.") + (alists::changed(s.id, false) || alists::changed(s.id, true) || n != aud_entries(s.id, false).size() ? "" : " Unchanged: the game picks as it always does."),
           [this, id = s.id] { if (id != aud_stage_) { aud_held_ = false; pages_[aud_list_page_]->cursor = pages_[aud_list_page_]->scroll = 0; } aud_stage_ = id; pages_[aud_list_page_]->parent = aud_stages_page_; enter(aud_list_page_); },
           [n] { return std::to_string(n); }, aud_list_page_);
      if (s.id == aud_stage_ && &p != pages_[page_].get()) p.cursor = (int)p.items.size() - 1;
    }
  } else if (page == aud_list_page_) {
    for (const StageName& s : kStages) if (s.id == aud_stage_) p.title = s.name;
    if (alists::is_series(aud_stage_)) p.title = alists::series_name(aud_stage_ - alists::kSeriesBase);
    if (aud_stage_ == alists::kMenu) p.title = "Menu";
    if (aud_stage_ == alists::kLobby) p.title = "Lobby";
    if (aud_stage_ == alists::kResults) p.title = "Results";
    if (alists::is_victory(aud_stage_)) p.title = std::string(aud_fighter_name(aud_stage_ - alists::kVictoryBase)) + ": victory";
    if (alists::is_credits(aud_stage_)) p.title = std::string(aud_fighter_name(aud_stage_ - alists::kCreditsBase)) + ": credits";
    const AudRows rows = aud_rows(aud_stage_, aud_held_);
    const alists::List& l = rows.all;
    const std::string series = rows.series >= 0 ? alists::series_name(rows.series) : "";
    for (size_t i = 0; i < l.size(); ++i) {
      const int share = alists::share(l, i);
      if (i >= rows.own.size()) link(aud_entry_name(l[i], aud_stage_), "From the " + series + " series list, shared by its stages: about " + std::to_string(share) + " times in 100 here. Change it there (Music, Series).", [] {}, {});
      else link(aud_entry_name(l[i], aud_stage_), std::string(!l[i].song.empty() ? "One of your songs." : aud_stage_ == alists::kLobby ? "Whatever the game is playing goes on. It stays in the list; at 0 it never does." : aud_stage_ == alists::kResults ? "The results screen stays silent after the victory theme, as in the game. It stays in the list; at 0 it never does." : alists::is_credits(aud_stage_) ? "The game's own pick for these credits. It stays in the list; at 0 it never plays." : "The game's own song. It stays in the list; at 0 it never plays.") + (alists::is_victory(aud_stage_) && !l[i].song.empty() ? " Here it plays once, without a loop." : "") + " Left and Right change how likely it is: now about " + std::to_string(share) + " times in 100.", [] {}, {});
    }
    if (rows.series >= 0) link("Series songs", "On: the songs in the " + series + " series list can play on this stage too.", [] {}, {});
    link("Add a song", alists::is_series(aud_stage_) ? "Put one of your songs in this list. Every stage of the series can then play it." : "Put one of your songs in this list.", [] {}, {});
  } else if (page == aud_songs_page_) {
    for (const alib::Song& s : alib::list()) {
      link(s.name, (s.loop_at == alib::kNoLoop ? std::string("Plays once, no loop.") : "Loops from " + aud_time(s.loop_at / 32000.0) + " to " + aud_time(s.samples / 32000.0) + "."),
           [this, id = s.id] { aud_song_ = id; pages_[aud_song_page_]->cursor = 0; enter(aud_song_page_); }, [len = s.samples] { return aud_time(len / 32000.0); }, aud_song_page_);
      p.items.back().right = s.id;   // (kept here for the window beside the list)
      if (s.id == aud_song_ && &p != pages_[page_].get()) p.cursor = (int)p.items.size() - 1;
    }
    link("Add a song", "A song from this PC: WAV, MP3, OGG, FLAC, HPS, BRSTM, BCSTM, BFSTM, NUS3AUDIO or LOPUS.", open_add, {});
  } else if (page == aud_song_page_) {
    alib::Song s;
    const bool there = alib::find(aud_song_, s);
    p.title = there ? s.name : "Song";
    if (there) {
      // What a row changes is heard once the song is written again: on Play, or when the page is left.
      auto change = [this](std::function<void(alib::Song&)> f) {
        alib::Song n;
        if (!alib::find(aud_song_, n)) return;
        audio_stop();
        f(n);
        if (!alib::set(n)) aud_note_ = "It could not be saved: is the disk full?";
      };
      {
        Item i;
        i.kind = Item::Action; i.label = "Play";
        i.label_fn = [this] { return aud_playing_ == aud_song_ && !aud_song_.empty() ? std::string("Stop") : std::string("Play"); };
        i.description = "Hear the song from its start.";
        i.act = [this] {
          if (!aud_playing_.empty()) { audio_stop(); return Outcome::None; }
          aud_play_wanted_ = true;   // update_audio writes it first when a setting changed
          return Outcome::None;
        };
        p.items.push_back(std::move(i));
      }
      link("Loop", "Where the song goes back to when it reaches its end, set on its sound wave.", [this] {
        audio_stop();
        if (alib::read(aud_song_)) aud_ed_.wanted = true;   // update_audio opens the editor when the sound is there
      }, [this] { alib::Song n; return alib::find(aud_song_, n) ? aud_loop_text(n) : std::string(); }, aud_loop_page_);
      {
        Item i;
        i.kind = Item::Choice; i.label = "Level to the game"; i.choices = {"Off", "On"};
        i.description = "On: the song is made as loud as the game's own music, so quiet and loud songs sit together. Off: as loud as its file.";
        i.get = [this] { alib::Song n; return alib::find(aud_song_, n) && n.level ? 1 : 0; };
        i.set = [change](int k) { change([k](alib::Song& n) { n.level = k != 0; }); };
        p.items.push_back(std::move(i));
      }
      {
        Item i;
        i.kind = Item::Choice; i.label = "Volume";
        for (int db = alib::kVolumeLow; db <= alib::kVolumeHigh; ++db) i.choices.push_back((db > 0 ? "+" : "") + std::to_string(db) + " dB");
        i.description = "A little louder or quieter than that, for this song only.";
        i.get = [this] { alib::Song n; return alib::find(aud_song_, n) ? n.volume - alib::kVolumeLow : -alib::kVolumeLow; };
        i.set = [change](int k) { change([k](alib::Song& n) { n.volume = k + alib::kVolumeLow; }); };
        p.items.push_back(std::move(i));
      }
      {
        Item i;
        i.kind = Item::Choice; i.label = "Cut the end";
        for (int t : aud_cuts()) i.choices.push_back(aud_cut_name(t));
        i.description = "Take silence or an unwanted ending off the song.";
        i.get = [this] {
          alib::Song n;
          if (!alib::find(aud_song_, n)) return 0;
          const std::vector<int>& c = aud_cuts();
          return (int)(std::lower_bound(c.begin(), c.end(), n.cut) - c.begin());
        };
        i.set = [change](int k) { change([k](alib::Song& n) { const std::vector<int>& c = aud_cuts(); n.cut = c[(size_t)std::clamp(k, 0, (int)c.size() - 1)]; }); };
        p.items.push_back(std::move(i));
      }
      link("Rename", "Its name in your lists. Up to 20 letters.", [this] { alib::Song k; if (alib::find(aud_song_, k) && cosmetics_) cosmetics_->type_name(k.name, "Song's name"); }, {});
      link("Used in", "The lists this song is in. Put it in one from Music, Stages.", [] {}, [this] { const size_t n = alists::in_lists(aud_song_); return std::to_string(n) + (n == 1 ? " list" : " lists"); });
      link("Delete", "Remove the song from this PC and from every list.", [this] {
        confirm_open_ = true;
        confirm_yes_ = false;
        confirm_title_ = "Delete this song?";
        confirm_text_ = "It cannot be brought back.";
        confirm_action_ = [this] {
          audio_stop();
          if (!alib::remove(aud_song_)) { aud_note_ = "It could not be deleted."; return; }
          alists::forget(aud_song_);
          aud_song_.clear();
          enter(aud_songs_page_);
        };
      }, {});
    }
  }
  for (Item& i : p.items) {   // a note about what went wrong or was done takes the description's place
    const std::string d = i.description;
    i.describe = [this, d] { return aud_note_.empty() ? d : aud_note_; };
  }
  if (p.items.empty()) return;
  p.cursor = std::clamp(p.cursor, 0, (int)p.items.size() - 1);
  p.scroll = std::clamp(p.scroll, std::max(0, p.cursor - visible_rows(p) + 1), p.cursor);
}

// Every frame, on any page. True: a window of these pages is up and took the input.
bool Menu::update_audio(const Buttons& in) {
  if (aud_page_ < 0) return false;
  const auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  const bool here = audio_page(page_);
  // Files dropped on the game's window are songs to add while these pages are open; elsewhere they are nothing.
  if (env_.audio.dropped) {
    const std::vector<std::string> files = env_.audio.dropped();
    if (here)
      for (const std::string& f : files)
        if (!alib::add(f)) aud_note_ = "No more songs fit: there are " + std::to_string(alib::kMost) + ".";
  }
  if (!here) { audio_stop(); aud_win_ = kAudNone; aud_ed_.wanted = false; aud_np_at_ = -1e9; return false; }
  // Music's last row, "Song name in a match": Left and Right turn it on or off (A, the row's own, shows it).
  if (page_ == aud_music_page_ && aud_win_ == kAudNone && (in.left || in.right) && pages_[page_]->cursor == (int)pages_[page_]->items.size() - 1) {
    aud_note_ = alists::set_song_name_on(!alists::song_name_on()) ? "" : "It could not be saved: is the disk full?";
    build_audio_page(*pages_[page_], page_);
    flash_ = 0.5f; sound(kSoundMove);
    return true;
  }
  if (page_ != aud_music_page_) aud_np_at_ = -1e9;
  // A sound effect's page: the window that chooses its song, and Left and Right on Start at and Volume.
  if (aud_win_ == kAudPickSfx) {
    const std::vector<alib::Song> songs = alib::list();
    if (songs.empty() || page_ != aud_sfx_sound_page_) { aud_win_ = kAudNone; return true; }
    aud_win_sel_ = std::clamp(aud_win_sel_, 0, (int)songs.size() - 1);
    if (in.up || in.down) { aud_win_sel_ = (aud_win_sel_ + (in.down ? 1 : (int)songs.size() - 1)) % (int)songs.size(); flash_ = 0.5f; sound(kSoundMove); }
    if (in.b) { aud_win_ = kAudNone; sound(kSoundBack); }
    else if (in.a) {
      aud_win_ = kAudNone;
      flash_ = 1.0f; sound(kSoundSelect);
      audio_sfx_set(0, 0, songs[(size_t)aud_win_sel_].id);
      build_audio_page(*pages_[page_], page_);
    }
    return true;
  }
  if (page_ == aud_sfx_sound_page_ && aud_win_ == kAudNone && (in.left || in.right)) {
    asfx::Mine m;
    const int row = pages_[page_]->cursor;
    if (asfx::mine(aud_sfx_id_, m) && (row == 3 || row == 4)) {
      const int d = in.right ? 1 : -1;
      const int start = row == 3 ? std::clamp(m.start + d, 0, asfx::kStartMost) : m.start;
      const int volume = row == 4 ? std::clamp(m.volume + d, asfx::kVolumeLow, asfx::kVolumeHigh) : m.volume;
      if (start == m.start && volume == m.volume) sound(kSoundError);
      else { audio_sfx_set(start, volume, std::string()); build_audio_page(*pages_[page_], page_); flash_ = 0.5f; sound(kSoundMove); }
      return true;
    }
  }
  // What ended: a song that was added opens its page once nothing more is being made.
  for (const alib::Done& d : alib::take_done()) {
    if (!d.error.empty()) { aud_note_ = (d.name.empty() ? std::string() : d.name + ": ") + d.error; aud_play_wanted_ = false; aud_ed_.wanted = false; sound(kSoundError); }
    else if (d.added) { aud_added_ = d.id; aud_note_.clear(); }
    else if (d.read && aud_ed_.wanted && d.id == aud_song_ && page_ == aud_song_page_) open_audio_loop();
  }
  if (page_ != aud_loop_page_ && !aud_ed_.wanted && aud_ed_.sound) { aud_ed_ = AudioLoop(); alib::forget(); }   // the editor's sound: tens of MB, given back
  const alib::Status st = alib::status();
  const bool busy = st.busy || st.waiting > 0;
  if (busy) {   // the bar is up: nothing else until it is done
    aud_win_ = kAudNone;
    if (!aud_playing_.empty()) { aud_playing_.clear(); if (env_.audio.play) env_.audio.play(""); }
    return true;
  }
  if (!aud_added_.empty()) {
    alib::Song s;
    if (alib::find(aud_added_, s)) {
      aud_song_ = aud_added_;
      aud_added_.clear();
      pages_[aud_song_page_]->cursor = 0;
      enter(aud_song_page_);
      aud_note_ = "Added.";
      sound(kSoundSelect);
      return true;
    }
    aud_added_.clear();
  }
  // A song whose settings changed is written again before it is heard, and when its page is left.
  if (page_ == aud_loop_page_) { update_audio_loop(in); return true; }
  if (page_ == aud_list_page_) { update_audio_list(in); return true; }
  aud_hearing_ = -1;
  if (!aud_song_.empty() && (page_ != aud_song_page_ || aud_play_wanted_)) {
    alib::Song s;
    if (alib::find(aud_song_, s) && s.stale) { alib::write(aud_song_); return true; }
  }
  if (aud_play_wanted_) {
    aud_play_wanted_ = false;
    const std::string path = alib::hps_path(aud_song_);
    if (page_ == aud_song_page_ && !path.empty() && env_.audio.play) { env_.audio.play(path); aud_playing_ = aud_song_; }
  }
  if (!aud_playing_.empty() && (page_ != aud_song_page_ || (env_.audio.position && env_.audio.position() == -1.0))) audio_stop();   // left, or a song without a loop is over
  if (aud_win_ == kAudNone) {
    if (in.up || in.down || in.b) aud_note_.clear();   // a note is read, then gone
    return false;
  }
  // ---- the windows
  if (in.b) { sound(kSoundBack); aud_win_ = kAudNone; return true; }
  if (aud_win_ == kAudAdd) {
    if (in.up || in.down) { aud_win_sel_ = (aud_win_sel_ + (in.down ? 1 : 2)) % 3; aud_win_note_.clear(); flash_ = 0.5f; sound(kSoundMove); }
    if (in.a) {
      flash_ = 1.0f;
      if (aud_win_sel_ == 0) {
        std::string why;
        const std::string path = env_.audio.pick ? env_.audio.pick(&why) : std::string();
        if (!why.empty()) { aud_win_note_ = why; sound(kSoundError); }
        else if (!path.empty()) {
          sound(kSoundSelect);
          aud_win_ = kAudNone;
          if (!alib::add(path)) aud_note_ = "No more songs fit: there are " + std::to_string(alib::kMost) + ".";
        }
      } else if (aud_win_sel_ == 1) {
        sound(kSoundError);   // there is nothing to press: the file is dropped on the window
      } else {
        sound(kSoundSelect);
        aud_win_ = kAudFolder;
        audio_count_fresh();
      }
    }
  } else if (aud_win_ == kAudFolder) {
    if (in.a) {
      int added = 0;
      for (const alib::Waiting& w : alib::waiting())
        if (w.fresh && alib::add(w.path)) ++added;
      sound(added ? kSoundSelect : kSoundError);
      if (added) aud_win_ = kAudNone;
      else audio_count_fresh();
    }
  }
  return true;
}

// The window beside the list: the song under the cursor (its wave, where it loops, the play head), or a still picture.
void Menu::draw_audio_window(Canvas& c, const Page& p, float x0, float y0, float x1, float y1) const {
  const float cx = (x0 + x1) * 0.5f;
  const Color soft(190, 240, 240), dim(190, 220, 220);
  const auto centred = [&](const std::string& s, float y, float px, Color col, float most) {
    const float w = text_width(s, px);
    if (w > most) px *= most / w;
    text(c, cx - text_width(s, px) * 0.5f, y, px, col, s, 0.0f);
  };
  if (page_ == aud_list_page_) {   // what the list comes to, as one bar and its parts
    static const Color kParts[6] = {Color(150, 160, 210), Color(110, 120, 170), Color(255, 214, 90), Color(240, 150, 70), Color(120, 220, 150), Color(230, 110, 170)};
    const AudRows rows = aud_rows(aud_stage_, aud_held_);
    const alists::List& l = rows.all;
    centred(aud_held_ ? "HOLDING L OR R" : "WHAT YOU WILL HEAR", y0 + 14, 12.0f, soft, x1 - x0 - 30);
    int sum = 0;
    for (const alists::Entry& e : l) sum += e.chance;
    const float bx0 = cx - 104.0f;
    float x = bx0;
    for (size_t i = 0; i < l.size() && sum > 0; ++i) {
      const float w = 208.0f * (float)l[i].chance / (float)sum;
      c.rect(x, y0 + 34, x + w, y0 + 54, kParts[i % 6]);
      if ((int)i == p.cursor && w > 3) frame_edge(c, x + 1, y0 + 35, x + w - 1, y0 + 53, 1.0f, 2.0f, kWhite);
      x += w;
    }
    if (sum == 0) centred(l.empty() ? "No songs in this list yet." : "Every song is at 0: the game picks.", y0 + 38, 11.0f, dim, 200);
    for (size_t i = 0; i < l.size(); ++i) {
      const float y = y0 + 64 + (float)i * 17;
      if (y > y0 + 150) break;
      const Color col = (int)i == p.cursor ? kWhite : dim;
      c.rect(bx0, y + 3, bx0 + 10, y + 13, kParts[i % 6]);
      std::string name = aud_entry_name(l[i], aud_stage_);
      float px = 13.0f;
      const float w = text_width(name, px);
      if (w > 140) px *= 140 / w;
      text(c, bx0 + 16, y, px, col, name, 0.0f);
      const std::string pc = std::to_string(alists::share(l, i)) + "%";
      text(c, bx0 + 210 - text_width(pc, 13.0f), y, 13.0f, col, pc, 0.0f);
    }
    if (alists::is_series(aud_stage_)) centred("Rolled together with each stage's own songs", y1 - 14, 10.0f, Color(150, 200, 200), x1 - x0 - 16);
    else if (!alists::changed(aud_stage_, aud_held_) && rows.all.size() == rows.own.size()) centred("Unchanged: the game picks as it always does", y1 - 14, 10.0f, Color(150, 200, 200), x1 - x0 - 16);
    return;
  }
  std::string id;
  if (page_ == aud_song_page_) id = aud_song_;
  else if (page_ == aud_songs_page_ && p.cursor >= 0 && p.cursor < (int)p.items.size()) id = p.items[(size_t)p.cursor].right;
  alib::Song s;
  if (id.empty() || !alib::find(id, s)) {
    centred("AUDIO", y0 + 14, 12.0f, soft, x1 - x0 - 30);
    for (int i = 0; i < 26; ++i) {   // a still picture of sound
      const float v = 0.25f + 0.75f * std::fabs(std::sin((float)i * 0.7f + 1.0f) * std::cos((float)i * 1.3f + 0.4f));
      const float bx = cx - 104.0f + 4.0f + (float)i * 8.0f, by = y1 - 30.0f;
      c.rect(bx, by - v * 120.0f, bx + 6.0f, by, mix(Color(69, 225, 225), kWhite, v * 0.4f));
    }
    return;
  }
  std::string upper = s.name;
  for (char& ch : upper) ch = (char)std::toupper((unsigned char)ch);
  centred(upper, y0 + 14, 12.0f, soft, x1 - x0 - 36);
  // The wave: kWaveColumns columns, one pixel each at the menu's own size.
  const float wx0 = cx - (float)alib::kWaveColumns * 0.5f, wy0 = y0 + 34, wy1 = y0 + 106, mid = (wy0 + wy1) * 0.5f;
  c.rect(wx0, wy0, wx0 + (float)alib::kWaveColumns, wy1, Color(0, 0, 0, 90));
  c.rect(wx0, mid - 0.5f, wx0 + (float)alib::kWaveColumns, mid + 0.5f, Color(69, 225, 225, 110));
  for (size_t i = 0; i < s.wave.size() && i < (size_t)alib::kWaveColumns; ++i) {
    const float h = std::max(0.5f, (float)s.wave[i] / 255.0f * (wy1 - wy0) * 0.5f);
    c.rect(wx0 + (float)i, mid - h, wx0 + (float)i + 1.0f, mid + h, Color(120, 235, 235));
  }
  const float per = s.samples ? (float)alib::kWaveColumns / (float)s.samples : 0.0f;
  if (s.loop_at != alib::kNoLoop) {
    const float a = wx0 + (float)s.loop_at * per, b = wx0 + (float)alib::kWaveColumns;
    c.rect(a, wy0, a + 1.5f, wy1, Color(120, 255, 150));
    c.rect(b - 1.5f, wy0, b, wy1, kValue);
  }
  if (aud_playing_ == id && env_.audio.position) {
    const double at = env_.audio.position();
    if (at >= 0.0) { const float h = wx0 + std::min((float)alib::kWaveColumns - 1.0f, (float)(at * 32000.0) * per); c.rect(h, wy0, h + 1.0f, wy1, kWhite); }
  }
  const auto row = [&](int k, const char* label, const std::string& value) {
    const float y = y0 + 118 + (float)k * 18;
    text(c, wx0, y, 13.0f, dim, label, 0.0f);
    text(c, wx0 + (float)alib::kWaveColumns + 2 - text_width(value, 13.0f), y, 13.0f, kWhite, value, 0.0f);
  };
  char size[24];
  std::snprintf(size, sizeof size, "%.1f MB", (double)s.bytes / (1024.0 * 1024.0));
  row(0, "Length", aud_time(s.samples / 32000.0));
  row(1, "Loop", aud_loop_text(s));
  row(2, "Level", s.level ? "To the game" : "As its file");
  row(3, "Size", size);
  if (s.stale) centred("Changed: written when you play it or go back", y1 - 14, 10.0f, Color(150, 200, 200), x1 - x0 - 16);
}

// Over the page: the windows for adding a file, and the bar while a song is made.
void Menu::draw_audio_over(Canvas& c) const {
  // "Song name in a match" shown (A on its row): as the game draws it over a match (gx_osd.cpp, show_song).
  if (const double t = (time_ - aud_np_at_) * 60.0; page_ == aud_music_page_ && t >= 0 && t < 254) {
    const float k = t < 24 ? 1 - (float)std::sqrt(t / 24) : t > 230 ? std::min(1.0f, (float)(((t - 230) / 24) * ((t - 230) / 24))) : 0.0f;
    std::string name = "Night Drive";
    { const std::vector<alib::Song> mine = alib::list(); if (!mine.empty()) name = mine[0].name; }
    float px = 18.0f;
    while (px > 9.0f && text_width(name, px) > 300.0f) px -= 0.5f;
    const float x = 626 + k * 260, w = std::max(text_width(name, px), 60.0f) + 20, a = 1 - k * 0.4f;
    const Color dark(8, 8, 24, (int)(199 * a));
    c.hgradient(x - w - 30, 30, x - w - 30 + (w + 30) * 0.25f, 68, Color(8, 8, 24, 0), dark);
    c.rect(x - w - 30 + (w + 30) * 0.25f, 30, x, 68, dark);
    c.rect(x - w - 4, 66, x, 67.5f, kValue.alpha(a));
    text(c, x - 8 - text_width("MUSIC", 9.0f), 33, 9.0f, kValue.alpha(a), "MUSIC", 0.0f, false);
    text(c, x - 8 - text_width(name, px), 44 + (18.0f - px) * 0.5f, px, kWhite.alpha(a), name);
  }
  const alib::Status st = alib::status();
  const bool busy = st.busy || st.waiting > 0;
  if (!busy && aud_win_ == kAudNone) return;
  if (!busy && (aud_win_ == kAudPick || aud_win_ == kAudPickSfx)) {   // a song for the list: those not in it yet; for a sound: any
    const alists::List l = aud_win_ == kAudPickSfx ? alists::List() : aud_entries(aud_stage_, aud_held_);
    std::vector<alib::Song> songs;
    for (const alib::Song& s : alib::list()) { bool in = false; for (const alists::Entry& e : l) in = in || e.song == s.id; if (!in) songs.push_back(s); }
    c.rect(0, 0, 640, 480, Color(0, 0, 10, 153));
    frame_box(c, 150, 110, 490, 350, 12.0f, 3.0f, scaled(light_now_, 0.93f), Color(6, 4, 20, 240));
    text(c, 172, 124, 20.0f, kLabel, "Add a song", 0.2f);
    const int top = std::clamp(aud_win_sel_ - kAudPickRows + 1, 0, std::max(0, (int)songs.size() - kAudPickRows));
    for (int i = top; i < (int)songs.size() && i < top + kAudPickRows; ++i) {
      const float y = 158 + (float)(i - top) * 26;
      const bool on = aud_win_sel_ == i;
      if (on) paint::gold_plate(c, 166, 474, y - 3, 25, (float)time_, flash_);
      float px = 18.0f;
      const float w = text_width(songs[(size_t)i].name, px);
      if (w > 200) px *= 200 / w;
      text(c, 186, y, px, on ? Color(50, 32, 0) : kLabel, songs[(size_t)i].name, 0.2f, !on);
      const std::string len = aud_time(songs[(size_t)i].samples / 32000.0);
      text(c, (on ? 440 : 462) - text_width(len, 14.0f), y + 2, 14.0f, on ? Color(50, 32, 0) : kValue, len, 0.0f, !on);
    }
    text(c, 172, 334 - 4, 12.0f, kValue, "A", 0.0f); text(c, 186, 330, 12.0f, Color(170, 172, 196), "Add it", 0.0f);
    text(c, 246, 330, 12.0f, kValue, "B", 0.0f); text(c, 260, 330, 12.0f, Color(170, 172, 196), "Back", 0.0f);
    return;
  }
  const Color edge = scaled(light_now_, 0.93f), inside(6, 4, 20, 240), body(190, 192, 214), hint(170, 172, 196);
  c.rect(0, 0, 640, 480, Color(0, 0, 10, 153));
  const auto wrapped = [&](const std::string& s, float x, float y, float px, float width, Color col) {
    std::string line;
    size_t at = 0;
    while (at <= s.size()) {
      const size_t space = s.find(' ', at);
      const std::string word = s.substr(at, space == std::string::npos ? std::string::npos : space - at);
      const std::string longer = line.empty() ? word : line + " " + word;
      if (!line.empty() && text_width(longer, px) > width) { text(c, x, y, px, col, line, 0.0f); y += px + 4; line = word; }
      else line = longer;
      if (space == std::string::npos) break;
      at = space + 1;
    }
    if (!line.empty()) text(c, x, y, px, col, line, 0.0f);
  };
  const auto hints = [&](float x, float y, std::initializer_list<std::pair<const char*, const char*>> all) {
    for (const auto& h : all) {
      text(c, x, y, 12.0f, kValue, h.first, 0.0f);
      x += text_width(h.first, 12.0f) + 6;
      text(c, x, y, 12.0f, hint, h.second, 0.0f);
      x += text_width(h.second, 12.0f) + 18;
    }
  };
  if (busy) {
    frame_box(c, 130, 170, 510, 300, 12.0f, 3.0f, edge, inside);
    text(c, 150, 184, 19.0f, kLabel, st.adding ? "Adding the song" : st.reading ? "Reading the song" : "Writing the song", 0.2f);
    float px = 13.0f;
    const float w = text_width(st.name, px);
    if (w > 340) px *= 340 / w;
    text(c, 150, 212, px, kWhite, st.name, 0.0f);
    c.rect(150, 236, 490, 248, Color(40, 42, 70));
    c.rect(150, 236, 150 + 340 * std::clamp(st.progress, 0.0f, 1.0f), 248, kValue);
    const std::string step = st.reading && st.step > 0 ? std::string("Getting its sound ready") : st.step == 0 ? (st.detail.empty() ? std::string("Reading") : "Reading: " + st.detail) : st.step == 1 ? std::string("Changing it to 32,000 Hz") : std::string("Writing the game's format");
    text(c, 150, 258, 12.0f, body, st.waiting > 0 ? step + "   (" + std::to_string(st.waiting) + " more after it)" : step, 0.0f);
    return;
  }
  if (aud_win_ == kAudAdd) {
    frame_box(c, 110, 120, 530, 360, 12.0f, 3.0f, edge, inside);
    text(c, 132, 134, 20.0f, kLabel, "Add a file", 0.2f);
    const std::string waiting = aud_fresh_ == 0 ? std::string("no new file is waiting there.") : aud_fresh_ == 1 ? std::string("1 file is waiting there.") : std::to_string(aud_fresh_) + " files are waiting there.";
    const std::pair<const char*, std::string> rows[3] = {
        {"Choose a file", "Opens Windows' own file window. Needs a mouse or a keyboard."},
        {"Drop it on the game", "Drag a file from a folder onto the game's window. It is added at once."},
        {"From the import folder", "cosmetics/import beside the game: " + waiting}};
    for (int i = 0; i < 3; ++i) {
      const float y = 172 + (float)i * 34;
      const bool on = aud_win_sel_ == i;
      if (on) paint::gold_plate(c, 126, 514, y - 3, 28, (float)time_, flash_);
      text(c, 146, y, 19.0f, on ? Color(50, 32, 0) : kLabel, rows[i].first, 0.2f, !on);
    }
    wrapped(aud_win_note_.empty() ? rows[aud_win_sel_].second : aud_win_note_, 132, 286, 13.0f, 380, aud_win_note_.empty() ? body : kValue);
    hints(132, 334, {{"A", "Choose"}, {"B", "Back"}});
  } else if (aud_win_ == kAudFolder) {
    frame_box(c, 110, 150, 530, 330, 12.0f, 3.0f, edge, inside);
    text(c, 132, 164, 20.0f, kLabel, "Import folder", 0.2f);
    wrapped("Put songs in this folder with any file manager, on this PC or over the network. They are listed here the next time this page opens.", 132, 196, 13.0f, 380, body);
    text(c, 132, 252, 14.0f, kValue, "cosmetics/import", 0.0f);
    std::string line = aud_fresh_ ? std::to_string(aud_fresh_) + " new: " + aud_fresh_names_ : std::string("Nothing new is in it.");
    float px = 13.0f;
    const float w = text_width(line, px);
    if (w > 380) px *= 380 / w;
    text(c, 132, 272, px, kWhite, line, 0.0f);
    if (aud_fresh_) hints(132, 304, {{"A", aud_fresh_ == 1 ? "Add it" : "Add them"}, {"B", "Back"}});
    else hints(132, 304, {{"B", "Back"}});
  }
}

// ---------------------------------------------------------------- the loop editor
namespace {
constexpr double kAudZooms[] = {0, 60, 20, 6, 2, 0.5, 0.1, 0.02, 0.004};   // seconds in view; 0: the whole song
constexpr float kEdX0 = 36, kEdX1 = 604;
std::string aud_exact(size_t frame) {
  const double s = (double)frame / 32000.0;
  char text[24];
  std::snprintf(text, sizeof text, "%d:%06.3f", (int)(s / 60), s - 60.0 * (int)(s / 60));
  return text;
}
std::string aud_commas(size_t v) {
  std::string s = std::to_string(v);
  for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert((size_t)i, ",");
  return s;
}
size_t aud_gap(size_t frames) { return std::min<size_t>(3200, frames / 2); }   // the least between the marks: a tenth of a second
double aud_view(const std::shared_ptr<const alib::Sound>& s, int zoom) {
  const double all = s ? (double)s->frames : 1.0;
  return zoom <= 0 ? all : std::min(all, kAudZooms[zoom] * 32000.0);
}
}  // namespace

// The sound was read: the marks from the song's settings, the whole song in view.
void Menu::open_audio_loop() {
  AudioLoop& e = aud_ed_;
  e = AudioLoop();
  e.sound = alib::sound();
  alib::Song s;
  if (!e.sound || e.sound->frames < 64 || !alib::find(aud_song_, s)) { e = AudioLoop(); aud_note_ = "Its sound could not be read."; return; }
  const size_t n = e.sound->frames, gap = aud_gap(n);
  e.end = s.loop_end ? std::min<size_t>(s.loop_end, n) : n;
  const size_t cut = (size_t)s.cut * 3200u;   // "Cut the end" comes in as where it ends
  if (!s.loop_end && cut) e.end = n > cut + alib::kShortest ? n - cut : std::min<size_t>(n, alib::kShortest);
  e.end = std::max(e.end, gap);
  e.start = std::min<size_t>(s.loop_start, e.end - gap);
  e.loop = s.loop;
  e.saved_start = e.start; e.saved_end = e.end; e.saved_loop = e.loop;
  e.centre = (double)e.start;
  enter(aud_loop_page_);
}

void Menu::update_audio_loop(const Buttons& in) {
  AudioLoop& e = aud_ed_;
  const auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  const auto stop = [&] { if (e.playing && env_.audio.play) env_.audio.play(""); e.playing = 0; e.restart_at = -1; };
  const auto leave_editor = [&] { stop(); enter(aud_song_page_); };
  if (!e.sound) { enter(aud_song_page_); return; }
  const size_t n = e.sound->frames, gap = aud_gap(n);
  const auto save = [&] {
    alib::Song s;
    if (!alib::find(aud_song_, s)) return false;
    s.loop_start = (uint32_t)e.start;
    s.loop_end = e.end >= n ? 0 : (uint32_t)e.end;
    s.cut = 0;   // the End mark is where it ends now
    s.loop = e.loop;
    if (!alib::set(s)) { e.note = "It could not be saved: is the disk full?"; e.note_at = time_; return false; }
    e.saved_start = e.start; e.saved_end = e.end; e.saved_loop = e.loop;
    e.note = "Loop saved."; e.note_at = time_;
    return true;
  };
  const auto play = [&](int kind) {
    if (!env_.audio.play_sound) return;
    const size_t from = kind == 2 ? 0 : (e.end > 96000 ? e.end - 96000 : 0);   // the last three seconds, then across the loop
    env_.audio.play_sound(std::shared_ptr<const std::vector<float>>(e.sound, &e.sound->stereo), from, e.end, e.loop ? e.start : SIZE_MAX);
    e.playing = kind;
    e.restart_at = -1;
  };
  if (e.playing && env_.audio.position && env_.audio.position() == -1.0) e.playing = 0;   // it played once and is over
  if (e.playing && e.restart_at >= 0 && time_ >= e.restart_at) play(e.playing);
  if (e.ask) {   // "Save the loop?" takes every press
    if (in.up || in.down) { e.ask_sel = (e.ask_sel + (in.down ? 1 : 2)) % 3; flash_ = 0.5f; sound(kSoundMove); }
    if (in.b) { e.ask = false; sound(kSoundBack); }
    else if (in.a) {
      flash_ = 1.0f;
      e.ask = false;
      if (e.ask_sel == 0) { if (save()) { sound(kSoundSelect); leave_editor(); } else sound(kSoundError); }
      else if (e.ask_sel == 1) { sound(kSoundBack); leave_editor(); }
      else sound(kSoundBack);
    }
    return;
  }
  const double view = aud_view(e.sound, e.zoom);
  const auto moved = [&] { e.centre = (double)(e.sel == 1 ? e.end : e.start); if (e.playing) e.restart_at = time_ + 0.2; };
  const auto move = [&](long long d) {
    size_t& mark = e.sel == 1 ? e.end : e.start;
    const long long low = e.sel == 1 ? (long long)(e.start + gap) : 0, high = e.sel == 1 ? (long long)n : (long long)(e.end - gap);
    const long long to = std::clamp((long long)mark + d, low, std::max(low, high));
    if ((size_t)to == mark) { sound(kSoundError); return; }
    mark = (size_t)to;
    moved();
  };
  if (in.left || in.right) {
    if (e.sel == 2) { e.loop = !e.loop; flash_ = 0.5f; sound(kSoundMove); if (e.playing) e.restart_at = time_ + 0.2; }
    else {
      e.held = time_ - e.moved_at < 0.3 ? e.held + 1 : 0;   // held: the steps grow, up to eight times
      e.moved_at = time_;
      const long long step = std::max(1LL, std::llround(view / 120.0 * std::min(8.0, 1.0 + e.held / 3.0)));
      move(in.left ? -step : step);
    }
  } else if ((in.c_left || in.c_right) && e.sel < 2) {
    move(in.c_left ? -1 : 1);
  } else if (in.up || in.down) {
    e.sel = (e.sel + (in.up ? 2 : 1)) % 3;
    if (e.sel < 2) e.centre = (double)(e.sel ? e.end : e.start);
    flash_ = 0.5f; sound(kSoundMove);
  } else if (in.l || in.r) {
    // The next view that is closer (R) or wider (L); those not shorter than the song are the whole song.
    const int count = (int)(sizeof kAudZooms / sizeof kAudZooms[0]);
    const auto closer = [&](int z) { return z > 0 && kAudZooms[z] * 32000.0 < (double)n; };
    int to = e.zoom;
    if (in.r) { for (int z = e.zoom + 1; z < count; ++z) if (closer(z)) { to = z; break; } }
    else { to = 0; for (int z = e.zoom - 1; z > 0; --z) if (closer(z)) { to = z; break; } }
    if (to == e.zoom) sound(kSoundError);
    else { e.zoom = to; if (e.sel < 2) e.centre = (double)(e.sel ? e.end : e.start); sound(kSoundMove); }
  } else if (in.a) {
    if (e.playing) stop(); else play(1);
    sound(kSoundSelect);
  } else if (in.y) {
    if (e.playing) stop(); else play(2);
    sound(kSoundSelect);
  } else if (in.z && e.sel < 2) {
    // The nearest point where the wave crosses the middle going up: a join there seldom clicks.
    const std::vector<float>& w = e.sound->stereo;
    const auto mono = [&](long long q) { return w[(size_t)q * 2] + w[(size_t)q * 2 + 1]; };
    const long long at = (long long)(e.sel ? e.end : e.start), low = e.sel == 1 ? (long long)(e.start + gap) : 1, high = e.sel == 1 ? (long long)n - 1 : (long long)(e.end - gap);
    long long best = -1;
    for (long long d = 0; d < 640 && best < 0; ++d)
      for (long long q : {at + d, at - d})
        if (q >= low && q >= 1 && q <= high && q < (long long)n && mono(q - 1) <= 0.0f && mono(q) > 0.0f) { best = q; break; }
    if (best < 0) { e.note = "No quiet point is near."; e.note_at = time_; sound(kSoundError); }
    else {
      (e.sel ? e.end : e.start) = (size_t)best;
      moved();
      e.note = "Moved to a quiet point."; e.note_at = time_;
      sound(kSoundSelect);
    }
  } else if (in.start) {
    sound(save() ? kSoundSelect : kSoundError);
  } else if (in.b) {
    sound(kSoundBack);
    if (e.dirty()) { e.ask = true; e.ask_sel = 0; }
    else leave_editor();
  }
}

void Menu::draw_audio_loop(Canvas& c) const {
  const AudioLoop& e = aud_ed_;
  alib::Song song;
  const bool there = alib::find(aud_song_, song);
  // The title bar as the lists have it.
  striped_tab(c, std::max(kListX + 136.0f, kListX + 18 + text_width("Loop", 26.0f)), 30, kPreviewX + kPreviewW, 56, scaled(light_now_, 0.93f));
  text(c, kListX + 4, 8, 13.0f, kLabel.alpha(0.75f), (there ? song.name : std::string("Song")) + " >", 0.15f);
  text(c, kListX + 4, 28, 26.0f, Color(224, 224, 238), "Loop", 0.2f);
  const Color edge = scaled(light_now_, 0.93f), dim(150, 152, 176), green(120, 255, 150), ink(50, 32, 0);
  frame_box(c, 20, 62, 620, 330, 12.0f, 3.0f, edge, Color(10, 9, 20, 235));
  frame_box(c, 18, 344, 622, 470, 12.0f, 3.0f, kBox, Color(6, 4, 20, 199), 0.0f);
  if (!e.sound) return;
  const alib::Sound& snd = *e.sound;
  const size_t n = snd.frames;
  const float W = kEdX1 - kEdX0;
  const double view = aud_view(e.sound, e.zoom);
  const double s0 = std::clamp(e.centre - view / 2, 0.0, (double)n - view), s1 = s0 + view;
  const auto px = [&](double s) { return kEdX0 + (float)((s - s0) / view) * W; };
  const auto right = [&](float x, float y, float size, Color col, const std::string& s) { text(c, x - text_width(s, size), y, size, col, s, 0.0f); };
  if (there) text(c, 38, 72, 15.0f, kLabel, song.name, 0.0f);
  {
    const double z = kAudZooms[e.zoom];
    char t[40];
    if (e.zoom == 0) std::snprintf(t, sizeof t, "Whole song");
    else if (z >= 1) std::snprintf(t, sizeof t, "%g s in view", z);
    else if (z >= 0.01) std::snprintf(t, sizeof t, "%d ms in view", (int)std::lround(z * 1000));
    else std::snprintf(t, sizeof t, "%d samples in view", (int)std::lround(z * 32000));
    right(602, 73, 13.0f, kValue, t);
  }
  // A stretch of the wave: one bar a pixel from the lowest to the highest sample in it; closer than a sample a pixel, a line
  // through the samples, and at the closest a dot on each. What comes after End is never heard: dimmer.
  const auto wave = [&](float y0, float y1, double from, double to) {
    const float mid = (y0 + y1) * 0.5f, half = (y1 - y0) * 0.5f;
    c.rect(kEdX0, y0, kEdX1, y1, Color(0, 0, 0, 90));
    c.rect(kEdX0, mid - 0.5f, kEdX1, mid + 0.5f, Color(69, 225, 225, 70));
    const double per = (to - from) / W;   // frames a pixel
    const Color heard(120, 235, 235), unheard(60, 105, 115);
    if (per >= 1.0) {
      for (int x = 0; x < (int)W; ++x) {
        const size_t a = (size_t)std::max(0.0, from + per * x), b = std::min(n, std::max(a + 1, (size_t)(from + per * (x + 1))));
        if (a >= n) break;
        int lo = 32767, hi = -32768;
        if (b - a >= 2 * alib::Sound::kBucket) {
          for (size_t k = a / alib::Sound::kBucket; k < (b + alib::Sound::kBucket - 1) / alib::Sound::kBucket && k < snd.low.size(); ++k) { lo = std::min(lo, (int)snd.low[k]); hi = std::max(hi, (int)snd.high[k]); }
        } else {
          for (size_t i = a * 2; i < b * 2; ++i) { const int v = (int)snd.stereo[i]; lo = std::min(lo, v); hi = std::max(hi, v); }
        }
        const float top = mid - (float)hi / 32768.0f * half, bottom = mid - (float)lo / 32768.0f * half;
        c.rect(kEdX0 + (float)x, std::min(top, bottom - 1.0f), kEdX0 + (float)x + 1.0f, bottom, a >= e.end ? unheard : heard);
      }
    } else {
      const size_t a = (size_t)std::max(0.0, std::floor(from)), b = std::min(n - 1, (size_t)std::ceil(to));
      const auto at = [&](size_t i) { return Pt{kEdX0 + (float)(((double)i - from) / per), mid - (snd.stereo[i * 2] + snd.stereo[i * 2 + 1]) * 0.5f / 32768.0f * half}; };
      for (size_t i = a; i < b; ++i) {
        Pt p0 = at(i), p1 = at(i + 1);
        if (p1.x < kEdX0 || p0.x > kEdX1) continue;
        p0.x = std::max(p0.x, kEdX0); p1.x = std::min(p1.x, kEdX1);
        line(c, p0, p1, 1.5f, i >= e.end ? unheard : heard);
      }
      if (to - from <= 256.0)
        for (size_t i = a; i <= b; ++i) { const Pt p = at(i); if (p.x >= kEdX0 && p.x <= kEdX1) disc(c, p.x, p.y, 2.0f, kWhite); }
    }
  };
  wave(92, 214, s0, s1);
  // The selected mark's box glows with the cursor's own pulse.
  const float pulse = (114.0f + 89.0f * std::cos(2.0f * kPi * ((float)time_ - 0.1f) / kPulse)) / 255.0f;
  const auto mark = [&](size_t s, Color col, const char* label, bool end, bool on) {
    if ((double)s < s0 || (double)s > s1) return;
    const float x = px((double)s), fx0 = end ? x - 34 : x, fx1 = end ? x : x + 42;
    c.rect(x - 0.75f, 92, x + 0.75f, 214, col);
    c.rect(fx0, 92, fx1, 105, col);
    text(c, end ? fx0 + 3 : fx0 + 6, 94, 10.0f, Color(10, 10, 20), label, 0.0f, false);
    if (on) frame_edge(c, x - 4, 90, x + 4, 216, 2.0f, 1.5f, kWhite.alpha(0.45f + pulse * 0.55f));
  };
  mark(e.start, green, "LOOP", false, e.sel == 0);
  if (e.loop || e.sel == 1) mark(e.end, kValue, "END", true, e.sel == 1);
  double head = -1;
  if (e.playing && env_.audio.position) { const double at = env_.audio.position(); if (at >= 0) head = at * 32000.0; }
  if (head >= s0 && head <= s1) c.rect(px(head) - 0.5f, 92, px(head) + 0.5f, 214, kWhite);
  // The whole song, and the part in view.
  wave(222, 242, 0, (double)n);
  {
    const auto all = [&](double s) { return kEdX0 + (float)(s / (double)n) * W; };
    const float a = all(s0), b = std::max(a + 3.0f, all(s1));
    frame_edge(c, a, 221, b, 243, 1.0f, 1.5f, kWhite);
    c.rect(all((double)e.start) - 0.5f, 222, all((double)e.start) + 0.5f, 242, green);
    c.rect(all((double)e.end) - 0.5f, 222, all((double)e.end) + 0.5f, 242, kValue);
    if (head >= 0) c.rect(all(head) - 0.5f, 222, all(head) + 0.5f, 242, kWhite);
  }
  text(c, kEdX0, 246, 10.0f, dim, aud_exact((size_t)s0), 0.0f);
  right(kEdX1, 246, 10.0f, dim, aud_exact((size_t)s1));
  // The three things to set.
  const auto item = [&](int i, float x0, float x1, const char* label, const std::string& value, const std::string& sub) {
    const bool on = e.sel == i;
    if (on) {
      paint::round_box(c, x0, 262, x1, 316, 6.0f, Color(255, 226, 122), Color(224, 164, 0));
      frame_edge(c, x0, 262, x1, 316, 6.0f, 1.5f, Color(203, 152, 50));
    }
    text(c, x0 + 16, 266, 13.0f, on ? ink : kLabel, label, 0.2f, !on);
    text(c, x0 + 16, 282, 17.0f, on ? ink : kWhite, value, 0.0f, !on);
    text(c, x0 + 16, 302, 10.0f, on ? ink : dim, sub, 0.0f, false);
  };
  const double repeats = (double)(e.end - e.start) / 32000.0;
  item(0, 30, 222, "Loop back to", aud_exact(e.start), "sample " + aud_commas(e.start));
  item(1, 226, 418, "End", aud_exact(e.end), "sample " + aud_commas(e.end));
  item(2, 422, 610, "Loop", e.loop ? "On" : "Off", e.loop ? (repeats < 1.0 ? std::string("under a second") : aud_time(repeats) + " repeats") : std::string("plays once"));
  // What the selected one is, whether it is saved, the buttons.
  static const char* const kWhat[3] = {"Where the song goes back to each time it reaches the end. Everything before it is the intro, heard once.",
                                       "Where the song stops and goes back. Anything after it is never heard.",
                                       "Off: the song plays once and stops, as a victory theme does."};
  {
    const std::string s = kWhat[e.sel];
    std::string row;
    float y = 358;
    size_t at = 0;
    while (at <= s.size()) {
      const size_t space = s.find(' ', at);
      const std::string word = s.substr(at, space == std::string::npos ? std::string::npos : space - at);
      const std::string longer = row.empty() ? word : row + " " + word;
      if (!row.empty() && text_width(longer, 15.0f) > 560) { text(c, 38, y, 15.0f, kWhite, row, 0.0f); y += 19; row = word; }
      else row = longer;
      if (space == std::string::npos) break;
      at = space + 1;
    }
    if (!row.empty()) text(c, 38, y, 15.0f, kWhite, row, 0.0f);
  }
  if (time_ - e.note_at < 2.5) text(c, 38, 398, 12.0f, kValue, e.note, 0.0f);
  right(602, 398, 12.0f, e.dirty() ? kValue : dim, e.dirty() ? "Not saved" : "Saved");
  {
    float x = 38, y = 418;
    static const char* const kHints[][2] = {{"< >", "Move"}, {"C-stick", "One sample"}, {"L R", "Zoom"}, {"Z", "Quiet point"}, {nullptr, nullptr},
                                            {"A", "Hear the loop"}, {"Y", "From the start"}, {"START", "Save"}, {"B", "Back"}};
    for (const auto& h : kHints) {
      if (!h[0]) { x = 38; y = 440; continue; }
      text(c, x, y, 12.0f, kValue, h[0], 0.0f);
      x += text_width(h[0], 12.0f) + 5;
      text(c, x, y, 12.0f, Color(170, 172, 196), h[1], 0.0f);
      x += text_width(h[1], 12.0f) + 16;
    }
  }
  if (e.ask) {
    c.rect(0, 0, 640, 480, Color(0, 0, 10, 153));
    frame_box(c, 150, 170, 490, 300, 12.0f, 3.0f, edge, Color(6, 4, 20, 240));
    text(c, 172, 184, 20.0f, kLabel, "Save the loop?", 0.2f);
    static const char* const kAnswers[3] = {"Save", "Don't save", "Keep editing"};
    for (int i = 0; i < 3; ++i) {
      const float y = 216 + (float)i * 26;
      const bool on = e.ask_sel == i;
      if (on) paint::gold_plate(c, 166, 474, y - 3, 24, (float)time_, flash_);
      text(c, 186, y, 18.0f, on ? ink : kLabel, kAnswers[i], 0.2f, !on);
    }
  }
}

// ---------------------------------------------------------------- a stage's list
void Menu::update_audio_list(const Buttons& in) {
  Page& p = *pages_[page_];
  const auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  const auto hush = [&] { if (aud_hearing_ >= 0 && env_.audio.play) env_.audio.play(""); aud_hearing_ = -1; };
  AudRows rows = aud_rows(aud_stage_, aud_held_);
  alists::List& l = rows.own;   // (what is changed and kept; the series' songs are changed in the series' own list)
  const bool series_list = !cosmetics_audio::stage_songs(aud_stage_);   // a list with one set: a series', the menus'
  const int n = rows.count();
  const auto on_series_song = [&] { return p.cursor >= (int)l.size() && p.cursor < (int)rows.all.size(); };
  const auto flip_series = [&] {
    aud_note_.clear();
    if (!alists::set_series_on(aud_stage_, !rows.on)) aud_note_ = "It could not be saved: is the disk full?";
    build_audio_page(p, page_);
    p.cursor = aud_rows(aud_stage_, aud_held_).toggle();
    flash_ = 0.5f; sound(kSoundMove);
  };
  p.cursor = std::clamp(p.cursor, 0, n - 1);
  const auto keep = [&] {
    if (!alists::put(aud_stage_, aud_held_, l)) aud_note_ = "It could not be saved: is the disk full?";
    build_audio_page(p, page_);
  };
  const bool x = in.x;
  if (aud_hearing_ >= 0 && env_.audio.position && env_.audio.position() == -1.0) aud_hearing_ = -1;   // a song without a loop is over
  if (aud_win_ == kAudPick) {
    std::vector<alib::Song> songs;
    for (const alib::Song& s : alib::list()) { bool in_it = false; for (const alists::Entry& e : l) in_it = in_it || e.song == s.id; if (!in_it) songs.push_back(s); }
    if (songs.empty()) { aud_win_ = kAudNone; return; }
    aud_win_sel_ = std::clamp(aud_win_sel_, 0, (int)songs.size() - 1);
    if (in.up || in.down) { aud_win_sel_ = (aud_win_sel_ + (in.down ? 1 : (int)songs.size() - 1)) % (int)songs.size(); flash_ = 0.5f; sound(kSoundMove); }
    if (in.b) { aud_win_ = kAudNone; sound(kSoundBack); }
    else if (in.a) {
      flash_ = 1.0f;
      sound(kSoundSelect);
      l.push_back({songs[(size_t)aud_win_sel_].id, -1, alists::kChanceNew});
      aud_win_ = kAudNone;
      keep();
      p.cursor = (int)l.size() - 1;
    }
    return;
  }
  if (in.up || in.down) {
    p.cursor = (p.cursor + (in.down ? 1 : n - 1)) % n;
    aud_note_.clear();
    flash_ = 0.5f; sound(kSoundMove);
  } else if ((in.left || in.right) && p.cursor < (int)l.size()) {
    alists::Entry& e = l[(size_t)p.cursor];
    const int to = std::clamp(e.chance + (in.right ? alists::kChanceStep : -alists::kChanceStep), 0, 100);
    if (to == e.chance) sound(kSoundError);
    else { e.chance = to; aud_note_.clear(); flash_ = 0.5f; sound(kSoundMove); keep(); }
  } else if ((in.left || in.right) && p.cursor == rows.toggle()) {
    flip_series();
  } else if ((in.left || in.right || x) && on_series_song()) {
    aud_note_ = "Change it in Music, Series."; sound(kSoundError);
  } else if (x && p.cursor < (int)l.size()) {
    if (l[(size_t)p.cursor].song.empty()) { aud_note_ = "The game's own songs stay. Set it to 0."; sound(kSoundError); }
    else { hush(); l.erase(l.begin() + p.cursor); sound(kSoundBack); keep(); }
  } else if (in.y && !series_list) {
    hush();
    aud_held_ = !aud_held_;
    p.cursor = p.scroll = 0;
    aud_note_.clear();
    sound(kSoundMove);
    build_audio_page(p, page_);
  } else if (in.a) {
    flash_ = 1.0f;
    if (p.cursor == rows.toggle()) {
      flip_series();
    } else if (on_series_song()) {
      aud_note_ = "Change it in Music, Series."; sound(kSoundError);
    } else if (p.cursor >= (int)l.size()) {   // Add a song
      bool any = false;
      for (const alib::Song& s : alib::list()) { bool in_it = false; for (const alists::Entry& e : l) in_it = in_it || e.song == s.id; any = any || !in_it; }
      if (!any) { aud_note_ = alib::count() ? "Every song of yours is in this list." : "You have no songs yet: add one in Music, My songs."; sound(kSoundError); }
      else if (l.size() >= alists::kMostEntries) { aud_note_ = "The list is full."; sound(kSoundError); }
      else { hush(); aud_win_ = kAudPick; aud_win_sel_ = 0; sound(kSoundSelect); }
    } else if (aud_hearing_ == p.cursor) {
      hush();
      sound(kSoundBack);
    } else {
      const alists::Entry& e = l[(size_t)p.cursor];
      hush();
      if (e.song.empty()) {
        int song = alists::game_song(aud_stage_, e.game);
        if (song < 0) song = alists::game_song(aud_stage_, 0);
        if (song >= 0 && env_.audio.play_game) { env_.audio.play_game(song); aud_hearing_ = p.cursor; }
        else if (song < 0) { aud_note_ = aud_stage_ == alists::kResults ? "Nothing to hear: the game has no results song." : "It is whatever the game is playing."; sound(kSoundError); }
      } else {
        alib::Song s;
        const std::string path = alib::hps_path(e.song);
        if (alib::find(e.song, s) && !s.stale && !path.empty() && env_.audio.play) { env_.audio.play(path); aud_hearing_ = p.cursor; }
        else { aud_note_ = "Its changes are not written yet: play it once in My songs."; sound(kSoundError); }
      }
    }
  } else if (in.b) {
    hush();
    sound(kSoundBack);
    enter(p.parent >= 0 ? p.parent : aud_stages_page_);   // where it was opened from: Stages, Series, Music
    return;
  }
  p.scroll = std::clamp(p.scroll, std::max(0, p.cursor - kAudListRows + 1), p.cursor);
}

// The list's own rows in the menu's frame: the two sets' tabs, then each song with its bar and what it comes to.
void Menu::draw_audio_list(Canvas& c, const Page& p) const {
  const Color ink(50, 32, 0), dim(120, 120, 145);
  frame_box(c, kListX, kListY, kListX + kListW, kListMaxBottom, 14.0f, 5.0f, scaled(light_now_, 0.93f), Color(6, 4, 20, 184));
  const char* const tabs[2] = {"Usual", "Holding L or R"};
  const bool series_list = !cosmetics_audio::stage_songs(aud_stage_);   // (one set: no tabs)
  for (int i = 0; i < 2 && !series_list; ++i) {
    const float x0 = i ? 146.0f : 42.0f, x1 = i ? 322.0f : 140.0f;
    const bool on = aud_held_ == (i == 1);
    paint::round_box(c, x0, 73, x1, 95, 5.0f, on ? Color(60, 70, 150) : Color(24, 26, 48), on ? Color(60, 70, 150) : Color(24, 26, 48));
    text(c, (x0 + x1 - text_width(tabs[i], 14.0f)) * 0.5f, 77, 14.0f, on ? kWhite : dim, tabs[i], 0.2f, on);
  }
  if (!series_list) text(c, 334, 78, 12.0f, kValue, "Y", 0.0f);
  const AudRows rows = aud_rows(aud_stage_, aud_held_);
  const alists::List& l = rows.all;
  const int n = rows.count();
  const Color teal(150, 210, 210);
  for (int i = p.scroll; i < n && i < p.scroll + kAudListRows; ++i) {
    const float y = 103 + (float)(i - p.scroll) * 27;
    const bool on = i == p.cursor;
    if (i >= (int)l.size()) {
      if (on) paint::gold_plate(c, 34, 354, y - 2, 25, (float)time_, flash_);
      text(c, 54, y, 20.0f, on ? ink : kLabel, i == rows.toggle() ? "Series songs" : "Add a song", 0.2f, !on);
      if (i == rows.toggle()) { const char* v = rows.on ? "On" : "Off"; /* left of the plate's knob */ text(c, 326 - text_width(v, 17.0f), y + 1, 17.0f, on ? ink : kValue, v, 0.0f, !on); }
      continue;
    }
    const alists::Entry& e = l[(size_t)i];
    const bool ser = i >= (int)rows.own.size();   // the series': shown, changed in its own list
    if (on) {
      paint::round_box(c, 34, y - 2, 354, y + 23, 5.0f, Color(255, 226, 122), Color(224, 164, 0));
      frame_edge(c, 34, y - 2, 354, y + 23, 5.0f, 1.5f, Color(203, 152, 50));
    }
    std::string name = aud_entry_name(e, aud_stage_);
    float px = 17.0f;
    const float w = text_width(name, px);
    if (w > 118) px *= 118 / w;
    text(c, 54, y + 1, px, on ? ink : ser ? teal : kLabel, name, 0.2f, !on);
    if (aud_hearing_ == i) { c.rect(40, y + 6, 43, y + 16, on ? ink : kValue); c.rect(45, y + 6, 48, y + 16, on ? ink : kValue); }   // it is playing
    const float bx0 = 198, bx1 = 292;
    c.rect(bx0, y + 7, bx1, y + 15, on ? Color(120, 84, 20) : Color(40, 42, 70));
    c.rect(bx0, y + 7, bx0 + (bx1 - bx0) * (float)e.chance / 100.0f, y + 15, on ? ink : ser ? Color(90, 190, 190) : e.song.empty() ? Color(150, 160, 210) : kValue);
    if (on && !ser) { text(c, 184, y + 4, 11.0f, ink, "<", 0.0f, false); text(c, 295, y + 4, 11.0f, ink, ">", 0.0f, false); }
    const int share = alists::share(l, (size_t)i);
    const std::string pc = std::to_string(share) + "%";
    text(c, 350 - text_width(pc, 15.0f), y + 2, 15.0f, on ? ink : share ? kWhite : dim, pc, 0.0f, !on);
  }
  if (p.scroll + kAudListRows < n) text(c, 188, 314, 12.0f, kValue, "v", 0.0f);
}
