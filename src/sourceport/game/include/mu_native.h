/* Included ahead of every game and SDK source file in the native build (-include). It supplies what
 * the console compiler provided as intrinsics, and nothing else. */
#ifndef MU_NATIVE_H
#define MU_NATIVE_H

/* Console code also uses NULL in integer contexts and variadic pointer lists. */
#ifndef NULL
#define NULL 0LL
#endif

/* Only the C table boundary is visible from an ELF host. Keeping the console's
 * libc/math symbols local prevents glibc from replacing simulation routines. */
#if defined(_WIN32)
#define MU_EXPORT __declspec(dllexport)
#else
#define MU_EXPORT __attribute__((visibility("default")))
#endif

#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif

/* Count leading zeros. The PowerPC instruction answers 32 for zero; the x86 one is undefined there. */
static inline int mu_cntlzw(unsigned int value) { return value ? __builtin_clz(value) : 32; }
/* float to unsigned as the console converts it: a negative value or a NaN gives 0 and a value
 * past the range gives the largest. The PC conversion wraps instead (-1 becomes 4294967295). */
static inline unsigned int mu_f2u(float value)
{
    if (!(value > 0.0f)) {
        return 0;
    }
    return value >= 4294967296.0f ? 0xFFFFFFFFu : (unsigned int) value;
}
#define __cntlzw(value) mu_cntlzw((unsigned int) (value))

/* The rest are real functions (shim/mu_math.c) because MetroTRK/intrinsics.h prototypes them by
 * these names, and a prototype must not meet a static inline. */
double mu_fabs(double x);
float mu_fabsf(float x);
float mu_fnmsubs(float a, float b, float c);
int mu_rlwinm(int value, int sh, int mb, int me);
int mu_rlwimi(int dst, int src, int sh, int mb, int me);
#define __fabs mu_fabs
#define __fabsf mu_fabsf
#define __fnmsubs mu_fnmsubs
#define __rlwinm mu_rlwinm
#define __rlwimi mu_rlwimi

/* dcbz: zero the 32-byte cache block holding base + offset. The THP decoder uses it to clear buffers. */
static inline void mu_dcbz(void* base, int offset)
{
    char* block = (char*) (((unsigned long long) (__UINTPTR_TYPE__) base + offset) & ~31ull);
    __builtin_memset(block, 0, 32);
}
#define __dcbz(base, offset) mu_dcbz((void*) (base), (int) (offset))

#include "math_native.h"
#include "mu_disc.h"

/* Deliver the handler the game installed for a hardware interrupt, the next time interrupts are on
 * (shim/mu_os.c). Used where the native build knows the hardware event has happened. */
void mu_raise_interrupt(int interrupt);

/* A wait the console left to the hardware: let the host run (retrace, disc, audio) and take what it
 * delivered. Placed in the game's busy-wait loops, which otherwise never see their flag change. */
void mu_poll(void);
#define HOST_POLL() mu_poll()

#include "mu_math_audit.h"

/* Online gameplay rules, shim/mu_online_rules.c: per-match configuration set at online match start
 * (constant for the match) and the native sites of PreventWobbling, the frozen Stadium toggle,
 * InitPause and the Stadium codes. */
#define MU_WOBBLE_COUNT(fp) (*(u8*) ((u8*) &(fp)->mv + 0x44))    /* fp+0x2384 */
#define MU_WOBBLE_LAST(fp) (*(u16*) ((u8*) &(fp)->mv + 0x46))    /* fp+0x2386 */
struct MatchExitInfo;
void mu_online_rules_set(int mode, int frozen_stadium, int is_teams, int local_port);
void mu_online_rules_clear(void);
int mu_online_rules_mode(void);            /* Slippi online mode id, -1 when not set */
int mu_online_frozen_stadium(void);        /* match-state alt stage mode byte */
int mu_online_rules_is_teams(void);
int mu_online_rules_local_port(void);    /* -1 when not set */
int mu_ps_frozen_toggle(void);             /* online byte online, the replay's toggle in playback */

/* Player options the host passes live (MuHostApi.game_options): the native equivalents of the
 * Legacy port codes. Values match MU_GAME_OPTION_* in mu_host.h (checked in shim/mu_entry.c). */
#define MU_OPTION_NO_SCREEN_SHAKE 0x1u
#define MU_OPTION_PAL_STOCK_ICONS 0x2u
#define MU_OPTION_VANILLA 0x4u
/* Slippi's "Widescreen 16:9" code (shim/mu_gecko.c): every perspective camera widens by 320/219 as
 * it loads, with Slippi's offscreen-bubble and nametag values. Nonzero while the player has it on. */
#define MU_OPTION_WIDESCREEN 0x10000000u
int mu_widescreen(void);
/* True 16:9 is on: the renderer shows more to each side while the game's cameras stay Melee's own.
 * mu_wide_picture() is nonzero with either widescreen mode, for the one thing both need from the
 * game: a fighter in the added sides is drawn (ftdrawcommon.c). */
#define MU_OPTION_TRUE_WIDESCREEN 0x20000000u
int mu_wide_picture(void);
/* How much wider the presented picture is than the game's camera (True widescreen), 1 otherwise. */
float mu_picture_widen(void);
/* Display-only options from the PC settings (MuHostApi.display_options, shim/mu_entry.c). Values
 * match MU_DISPLAY_OPTION_* in mu_host.h. */
unsigned int mu_display_options(void);
/* "Fountain of Dreams reflections": offline and online (shim/mu_gecko.c). */
#define MU_DISPLAY_FOD_REFLECTIONS 0x4u
/* "Freeze Final Destination": the background stays on its first form (gr/grlast.c). The player's
 * own choice, online too: online the background never touches the random seed (Slippi's
 * DesyncProofBGTransformations), and replay playback restores the seed after the stage runs. */
#define MU_DISPLAY_FREEZE_FD 0x10u
int mu_freeze_fd(void);
/* Slippi's presentation-only optional codes (shim/mu_gecko.c). Values match MU_GAME_OPTION_* in
 * mu_host.h. */
#define MU_OPTION_CENTER_2P_HUD 0x10u
#define MU_OPTION_FLASH_RED_LCANCEL 0x20u
#define MU_OPTION_FRIENDLY_INDICATORS 0x40u
struct StartMeleeData;
/* "Center Align 2P HUD" (8016E9AC, gm_Scene_Vs_OnEnter): the HUD layout to use, `vanilla` unless
 * ports 1 and 2 play and 3 and 4 are empty. */
int mu_center_2p_hud(const struct StartMeleeData* data, int vanilla);
/* The local player's in-game port in a running network match, or -1. */
int mu_online_local_index(void);
/* "Show Friendly Player Indicators": nonzero for the local player's slot in a network match with the
 * code on (its tag shows and reads YOU). */
int mu_friendly_local_tag(int slot);
int mu_friendly_indicators(void);   /* the code on and a network match running */
struct Fighter;
/* "Flash Red on Failed L-Cancel": the aerial landing marks a missed L-cancel; the next overlay reset
 * of that fighter turns into the red flash (nonzero: the reset is skipped). */
void mu_flash_red_lcancel_landing(struct Fighter* fp);
int mu_flash_red_lcancel_apply(struct Fighter* fp);
/* Read-only chat and rank getters (stubbed in shim/mu_noslippi.c). */
void mu_slippi_chat_latest(char* out, unsigned int cap);
int mu_ranked_rank_animating(void);
void mu_ranked_rank_summary(char* out, unsigned int cap);
int mu_lagless_fod_begin(void);   /* decides it for the stage being set up */
int mu_lagless_fod(void);
/* The Lossless adapter lag test (shim/mu_lagtest.c): the host's --lag-test launch. */
int mu_lag_test(void);
void mu_lag_test_default_rules(void);
void mu_lag_test_css_enter(void);
int mu_lag_test_visual_effects(int player);
/* The language chosen in the PC settings, in the game's own numbering: 0 Japanese, 1 English, or -1
 * when the choice is left to the game's save (Options > Language). lblanguage.c answers with it
 * wherever the game reads its saved language; the save is not changed. */
#define MU_OPTION_LANGUAGE_MASK 0xC0000000u
#define MU_OPTION_LANGUAGE_SHIFT 30
int mu_language_override(void);
/* The voices' own language (Options > Sound > VOICES), numbered the same: -1 the game's language's. lb/lbaudio_ax.c loads
 * its sounds by it (shim/mu_sound_menu_host.c). mu_voices_follow: the Language screen was used, and sets them too. */
int mu_voices(void);
void mu_voices_follow(void);

struct Fighter;
struct HSD_GObj;
unsigned int mu_game_options(void);   /* MuHostApi.game_options: the MU_OPTION_* bits */
/* shim/mu_redo.c: each drawn frame (gm/gmscene.c, after the XFB copy): the tick re-run keeps the state. */
void mu_redo_after_render(void);
void mu_redo_frame_begin(void);   /* top of an engine body: a re-run goes back to the kept state */
/* Automatic answers in the memory-card scene (shim/mu_card.c); the host decides (phase 2). */
int mu_card_boot_confirm(unsigned int channel, unsigned int decision);
unsigned int mu_music_volume(void);   /* MuHostApi.music_volume, 0-100 */

/* Legacy runs Slippi's "General Codes" and "Lagless FoD" on every boot; the native game carries the
 * same behavior as C at each patched site (shim/mu_gecko.c holds the shared parts). Nonzero unless
 * the host asked for the vanilla game. Latched at boot. */
int mu_general_codes(void);
int mu_unlock_all(void);   /* General Codes, "Unlock All Characters and Stages", switchable offline */
void mu_general_codes_boot(void);

/* UCF 0.84 (part of the General Codes). The pad-buffer code keeps, per controller port, the last
 * four raw stick samples and a fast-down-flick counter; the other UCF codes read them. */
struct Fighter;
void mu_ucf_pad_buffer(struct Fighter* fp);
void mu_ucf_dashback(struct Fighter* fp);
float mu_ucf_squatrv_threshold(struct Fighter* fp, float vanilla);
int mu_ucf_sdi(struct Fighter* fp);
int mu_ucf_shield_sdi(struct Fighter* fp);
int mu_ucf_shield_drop(struct Fighter* fp);
int mu_ucf_shield_drop_extended(struct Fighter* fp);
int mu_ucf_tumble_wiggle(struct Fighter* fp);
int mu_ucf_enabled(void);   /* General Codes on, and the replay (if any) carries UCF 0.84 or 0.8 */

/* Slippi replay playback (--replay), shim/mu_replay.c: the native form of Slippi's playback codes,
 * called from the sites those codes patch. Codes are MU_REPLAY_CODE_* in mu_host.h. */
#define MU_RC_UCF084 0x00000001u
#define MU_RC_NEUTRAL_SPAWN 0x00000002u
#define MU_RC_FREEZE_GLITCH 0x00000004u
#define MU_RC_INIT_STAGE_DATA 0x00000008u
#define MU_RC_INIT_PLAYER_DATA 0x00000010u
#define MU_RC_OFFSCREEN_DAMAGE 0x00000020u
#define MU_RC_DEAD_UP_FALL 0x00000040u
#define MU_RC_FD_BG_SEED 0x00000080u
#define MU_RC_PS_ZERO_BUFFER 0x00000100u
#define MU_RC_PS_IS_VALID 0x00000200u
#define MU_RC_PS_FROZEN_CHECK 0x00000400u
#define MU_RC_PS_FILE_LOAD 0x00000800u
#define MU_RC_WHISPY_FIX 0x00001000u
#define MU_RC_NANA_DETERMINISM 0x00002000u
#define MU_RC_PS_MONITOR 0x00004000u
#define MU_RC_PREVENT_WOBBLING 0x00008000u
#define MU_RC_UCF08 0x00020000u
#define MU_RC_PS_PRELOAD 0x00040000u
/* Slippi 3.7.0's Initialize Stage Data resets (Reset Castle Wind 801CD37C, Reset Kongo Log Bridge
 * 801D69B0). The host's MU_REPLAY_CODE_* for them must use the same bits. */
#define MU_RC_CASTLE_WIND_RESET 0x00080000u
#define MU_RC_KONGO_LOG_RESET 0x00100000u
struct StartMeleeData;
int mu_replay_on(void);
int mu_replay_code(unsigned int code);     /* playback and the replay carries the code */
int mu_replay_allows(unsigned int code);   /* not playback, or the replay carries the code */
int mu_replay_frame_index(void);
void mu_replay_boot_mode(unsigned char* mode);
void mu_replay_prepare_scene(void);
void mu_replay_start_melee(struct StartMeleeData* data);
void mu_replay_scene_think(int match_result);
int mu_replay_unseen(void);          /* a replay's frames on the way to where it is watched: undrawn, unheard */
void mu_replay_frame_begin(void);   /* top of an engine frame: the replay viewer's controls */
int mu_replay_terminated(void);
int mu_replay_stock_steal(int pad_port);
void mu_replay_input(struct Fighter* fp);
void mu_replay_post_frame(struct Fighter* fp);
void mu_replay_match_exit(void);
int mu_offscreen_damage_zone(struct Fighter* fp);
int mu_replay_ps_frozen(void);
void mu_refresh_part_matrices(struct Fighter* fp);
/* The native recording (Slippi's Recording codes), shim/mu_replay.c. */
void mu_replay_online_start(struct StartMeleeData* data, const unsigned char* msrb);   /* SendGameInfo, online */
void mu_replay_flush_frame(void);                  /* FlushFrameBuffer: the frame bookend */
void mu_replay_lcancel_reset(struct Fighter* fp);  /* ResetLCancelStatus */
void mu_replay_lcancel_landing(struct Fighter* fp);   /* GetLCancelStatus */
void mu_replay_record_whispy(int direction);       /* SendDreamlandInfo */
struct HSD_JObj;
void mu_replay_record_fountain(const struct HSD_JObj* platform, float height);   /* SendFountainInfo */
void mu_replay_record_stadium(int state, int kind);   /* SendStadiumInfo */
int mu_online_pending(void);                       /* shim/mu_online.c */
void mu_online_record_state(int* stable_finalized, int* game_over, int* disconnected);
struct gm_80479D58_t* mu_gm_engine_state(void);    /* gm/gmscene.c */

/* Rollback snapshot exclusions (shim/mu_exclusions.c). A file that owns state outside the
 * simulation (audio driver and mixer state, host plumbing, renderer bridges) names it with
 * MU_EXCLUSIONS(name, MU_EXCLUDE(sym), ...); a rename is then a compile error, not a silent gap.
 * Laid out as MuStateRegion. */
typedef struct MuExclusion {
    void* address;
    unsigned int size;
} MuExclusion;
#define MU_EXCLUDE(sym) { (void*) &(sym), (unsigned int) sizeof(sym) }
#define MU_EXCLUSIONS(name, ...)                                                   \
    unsigned int mu_exclusions_##name(const MuExclusion** out)                     \
    {                                                                              \
        static const MuExclusion list[] = { __VA_ARGS__ };                         \
        *out = list;                                                               \
        return (unsigned int) (sizeof list / sizeof list[0]);                      \
    }

/* Slippi online play, shim/mu_online.c: the native form of Slippi's online codes, called from the
 * sites those codes patch. Every hook does nothing unless an online match is running. */
struct PADStatus;
int mu_online_active(void);
int mu_online_pads_waiting(void);   /* an online match's first frames: every pad is held at nothing */
unsigned int mu_online_codes(void);   /* MU_RC_* an online match plays with (0 offline) */
int mu_online_is_test_run(void);      /* the host asked for a match without menus (kinds 1 and 2) */
int mu_online_p2p_menus(void);        /* 1: a peer-to-peer session through the online menus (kind 3) */
int mu_online_p2p_port(void);         /* ... and the local player's pad port in it */
int mu_online_engine_gate(int* pad_queue_count);   /* ForceEngineOnRollback */
void mu_audio_idle(void);                          /* audio blocks at their times during the frame wait (mu_os.c) */
void mu_online_frame_begin(void);                  /* StartEngineLoop */
int mu_online_frame_end(void);                     /* LoopEngineForRollback: 1 re-run, 2 done */
int mu_online_skip_pad_read(void);                 /* SkipNewInputFetchOnRollback */
int mu_online_pad_renew(struct PADStatus* stat);   /* TriggerSendInput: nonzero skips the sample */
int mu_online_pad_alarm_gate(void);                /* PreventPadAlarmDuringRollback */
void mu_online_after_pad_renew(void);              /* ForceInputRefetchOnAdvance */
void mu_online_start_melee(struct StartMeleeData* data);   /* InitOnlinePlay */
void mu_online_match_exit(void);
void mu_online_scene_loop_exit(void);              /* the scene loop left, maybe mid rollback */
void mu_online_reset_game_index(void);             /* a new opponent search: game reports count from 1 */
int mu_online_disconnected(void);                  /* ODB_IS_DISCONNECTED (InitPause) */
int mu_online_is_leaving(void);                    /* ODB_IS_LEAVING: left a Party match (Slippi 3.7.0) */
void mu_online_leave(void);                        /* InitPause: the local player LRA-Started out of Party */

/* Rollback-safe audio and rumble for online play, shim/mu_online_audio.c: sounds a re-executed
 * frame starts again adopt the voices its previous execution started; music and rumble requests
 * of a re-simulation wait for its end. Every hook does nothing unless an online match is running. */
enum { MU_SFX_NO_TICKET = -1, MU_SFX_ADOPTED = -2, MU_MUSIC_START = 1, MU_MUSIC_STOP = 2 };
int mu_online_resim_active(void);
void mu_online_audio_match_start(int local_index, int input_source);
void mu_online_audio_frame_begin(void);
void mu_online_audio_frame_end(void);
void mu_online_audio_rollback_end(void);
void mu_online_audio_match_exit(void);
void* mu_online_audio_state_address(void);
unsigned int mu_online_audio_state_size(void);
int mu_online_sfx_begin(int sound_id, int track, int* adopted_id);   /* PreventDuplicateSounds */
void mu_online_sfx_started(int ticket, int instance);                /* AssignSoundInstanceId */
int mu_online_sfx_protected(int instance);                           /* NoDestroyVoice */
int mu_online_music_defer(int op, const char* path, int volume, int track);   /* StartSong, Stop */

/* Music through the host jukebox, as the static recomp plays it (shim/mu_audio.c): nonzero unless
 * --vanilla-game. The sites are Slippi's MuteMusic, PreventMusicAlarm, StartSong, Stop and
 * VolumeChange codes. */
int mu_jukebox_music(void);
void mu_jukebox_play(int entrynum);            /* StartSong: the song's disc location to the jukebox */
void mu_jukebox_stop(void);                    /* Stop */
void mu_jukebox_volume(unsigned char volume);  /* VolumeChange: the music group volume, 0-254 */
int mu_online_motor_port(int chan, unsigned int command);            /* HandleRumble: -1 drops */
void mu_pad_motor(int port, int on);                                 /* shim/mu_pad.c */

/* Slippi online menus, shim/mu_slippi_menu.c (contract: run-source/s6-core-api.md). Everything is
 * inert unless the host set MU_OPTION_SLIPPI_MENUS (latched at boot). */
#define MU_OPTION_SLIPPI_MENUS 0x8u
enum { MU_SLP_MODE_RANKED, MU_SLP_MODE_UNRANKED, MU_SLP_MODE_DIRECT, MU_SLP_MODE_TEAMS,
       MU_SLP_MODE_PARTY };
enum { MU_SLP_OPT_LOGIN = 5, MU_SLP_OPT_LOGOUT = 6, MU_SLP_OPT_UPDATE = 7, };
enum { MU_SLP_APP_LOGGED_OUT, MU_SLP_APP_LOGGED_IN, MU_SLP_APP_UPDATE };
enum { MU_SLP_MM_IDLE, MU_SLP_MM_INITIALIZING, MU_SLP_MM_MATCHMAKING, MU_SLP_MM_OPPONENT_CONNECTING,
       MU_SLP_MM_CONNECTION_SUCCESS, MU_SLP_MM_ERROR };
enum { MU_SLP_STATE_CSS, MU_SLP_STATE_SSS, MU_SLP_STATE_VS, MU_SLP_STATE_RESULTS,
       MU_SLP_STATE_SPLASH, MU_SLP_STATE_GAME_SETUP };
enum { MU_SLP_WINNER_NULL = -1, MU_SLP_WINNER_LOST = 0, MU_SLP_WINNER_WON = 1 };
enum { MU_SLP_CB_NONE, MU_SLP_CB_CODE_LOCK_IN, MU_SLP_CB_SSS_LOCK_IN };
enum { MU_SLP_STAGE_UNSET = 0, MU_SLP_STAGE_PICK = 1, MU_SLP_STAGE_RANDOM = 3 };

typedef struct MuSlippiMenuState {
    unsigned char mode, app_state, force_clear, code_entry;
    unsigned char pause;
    signed char is_winner;
    unsigned char chose_stage, name_entry_index_flag;
    unsigned char callback;
    unsigned char team_idx;
    unsigned char frozen_toggle;
    unsigned char game_local_index;
    unsigned char sss_name_state;
    unsigned char css_scratch[32];
    unsigned char code_scratch[64];
} MuSlippiMenuState;

typedef struct MuMatchState {
    unsigned char connection_state, local_ready, remote_ready, local_index, remote_index;
    unsigned int rng_offset;
    unsigned char delay_frames;
    unsigned char user_chat_msg, opp_chat_msg, chat_player_index, user_rank, opp_rank;
    char local_name[31];
    char names[4][31];
    char opp_name[31];
    char codes[4][10];
    char uids[4][29];
    char error[241];
    unsigned char game_info[312];
    char match_id[51];
    unsigned char alt_stage_mode;
    unsigned char raw[1030];   /* Slippi 3.7.0's MSRB: 3.6.4's 962 bytes, ranked info and bot flags */
} MuMatchState;

typedef struct MuSlippiSelections {
    unsigned char team_id, char_id, char_color, char_opt;
    unsigned short stage_id;
    unsigned char stage_opt, online_mode, alt_stage_mode;
} MuSlippiSelections;
typedef struct MuCodeSuggestionReq {
    unsigned char input[24];
    unsigned char length;
    unsigned int index;
    unsigned char scroll, mode;
} MuCodeSuggestionReq;
typedef struct MuCodeSuggestion {
    unsigned char found;
    unsigned char text[24];
    unsigned char length;
    unsigned int index;
} MuCodeSuggestion;

int mu_slippi_menus_enabled(void);
MuSlippiMenuState* mu_slippi_state(void);
int mu_slippi_cmd(unsigned int cmd, const void* payload, unsigned int size, void* reply,
                  unsigned int reply_cap, unsigned int* reply_size);
int mu_slippi_fetch_app_state(void);                      /* B9 (and FA: is Ranked offered) */
/* FA: whether Slippi offers Ranked (the row stays shut without it). */
int mu_slippi_ranked_available(void);
int mu_slippi_menu_option(int row);
int mu_slippi_menu_count(void);
int mu_slippi_settings_row(void);   /* the online menu's Settings (mu_online_settings.h) */
struct HSD_Text;
int mu_slippi_ranked_header(char* out, unsigned int cap);
/* FA presentation lines: header, opponent, score, stage note, result rating, result change. */
int mu_slippi_ranked_line(unsigned int line, char* out, unsigned int cap);
int mu_slippi_ranked_lines(char lines[6][128]);
int mu_slippi_app_state(void);
const char* mu_slippi_user_name(void);
const char* mu_slippi_user_code(void);
int mu_slippi_load_match_state(MuMatchState* out);        /* B3; 0 on success */
const MuMatchState* mu_slippi_match_state(void);
void mu_slippi_find_opponent(int mode, const unsigned char* code_sjis18);
int mu_slippi_code_capacity(void);
void mu_slippi_find_opponent_text(int mode, const unsigned char* code, unsigned int bytes);   /* B4 */
void mu_slippi_set_selections(const MuSlippiSelections* s);                /* B5 */
void mu_slippi_cleanup_connections(void);                                   /* BA */
unsigned int mu_slippi_new_seed(void);                                      /* BC */
void mu_slippi_send_chat(int message_id);                                   /* BB */
int mu_slippi_code_suggestion(const MuCodeSuggestionReq* in, MuCodeSuggestion* out);   /* BE */
int mu_slippi_in_online_mode(void);
int mu_slippi_selected_mode(void);   /* the online mode picked on the menu, 2 = Direct */
int mu_slippi_online_state(void);
int mu_slippi_on_online_css(void);
int mu_slippi_on_online_sss(void);
int mu_slippi_in_online_game(void);
int mu_slippi_on_online_results(void);
int mu_slippi_on_online_splash(void);
int mu_slippi_zelda_is_sheik(void);
void mu_slippi_splash_init(void);
unsigned char mu_slippi_team_costume(int team, int ckind);
int mu_slippi_option_unlocked(int sel);
int mu_slippi_first_unlocked(void);
void mu_online_arm(int mode, int input_port);             /* shim/mu_online.c */
/* Hook-site entry points (core's own decomp sites). */
struct HSD_GObj;
/* Shared Ranked hooks: track A setup, track B CSS ranks, track C CSS reveal. */
void mu_ranked_setup_load(void* data);
void mu_ranked_setup_think(void);
void mu_ranked_setup_exit(void* data);
void mu_ranked_rank_enter(void);
void mu_ranked_rank_frame(void);
void mu_ranked_reveal_enter(void);
void mu_ranked_reveal_frame(void);
void mu_slippi_scene_install(void);                       /* gm_801A4510 */
unsigned char mu_slippi_boot_mode(unsigned char mode);    /* bootOnLeave */
void mu_slippi_menu_prep(void);                           /* gmmenumode onEnter */
int mu_slippi_menu_enter(int previous_mode, unsigned char* menu_kind, unsigned char* hovered);
void mu_slippi_main_menu_loaded(void);                    /* end of mnMain_Scene_OnEnter */
void mu_slippi_switch_to_online_menu(void);               /* main menu, Online Play */
int mu_slippi_menu_clear_check(int menus_differ);         /* fn_8022AFEC */
void mu_slippi_online_menu_think(struct HSD_GObj* gp);
int mu_slippi_css_text_heap(void);                        /* preloadState: 0 = vanilla size */
void mu_mnmain_install_online_menu(void);                 /* mn/mnmain.c */

/* Functions where the console compiler fused no single-precision multiply-add: GCC must not either
 * (tools/fma_exact/tag_no_contract.py lists them from the retail code and tags their definitions). */
#define MU_NO_CONTRACT __attribute__((optimize("fp-contract=off")))

/* One product rounded on its own before the surrounding sum: the console never fused a product
 * into a sqrtf argument (its sqrtf is inline; the argument is a variable first). GCC's
 * -ffp-contract=on only fuses inside one expression, so a statement expression blocks it
 * (tools/fma_exact/wrap_sqrt_args.py places these). */
#define MU_P(x) ({ __typeof__(x) mu_p_ = (x); mu_p_; })

/* An explicit console fmadds (exact product, one rounding in double, then to single). */
#define MU_FMADDS(a, b, c) ((float) __builtin_fma((double) (float) (a), (double) (float) (b), (double) (float) (c)))

/* Slippi online menus: VS splash, in-game names, online results (shim/mu_slippi_splash.c). */
struct HSD_JObj;
struct HSD_Text;
int mu_slippi_splash_active(void);                              /* 8:4 with the flag on */
void mu_slippi_splash_text(void);                               /* gm_Scene_IntroEasy_OnEnter */
unsigned int mu_slippi_splash_announce_char(unsigned int vanilla);   /* fn_80184AB8 */
void mu_slippi_splash_hide_letters(struct HSD_JObj* jobj);      /* fn_80184AB8 */
int mu_slippi_splash_skip_stage_number(void);                   /* fn_80184AB8 */
int mu_slippi_splash_hide_stage(struct HSD_JObj* jobj);         /* fn_8018504C: 1 = return */
void mu_slippi_ingame_hud_init(void);                           /* ifStatus_802F665C */
struct HSD_Text* mu_slippi_hud_text(void);                      /* disconnect/desync text */
int mu_slippi_hud_canvas(void);
int mu_slippi_digits_no_kerning(void);                          /* HSD_SisLib_803A67EC */
void mu_slippi_results_control_all_panels(void);                /* fn_80179350 */
unsigned char mu_slippi_results_slot_type(int port, unsigned char slot_type);  /* fn_80178BB4 */

/* Slippi online menus: connect-code entry and stage select (shim/mu_slippi_sss.c). */
void mu_slippi_sss_set_slpcss(void* root);   /* CSS: the slpCSS symbol after SceneLoadCSS loads it */
void* mu_slippi_sss_slpcss(void);            /* NULL until the CSS registered it */
int mu_slippi_sss_frozen(void);              /* frozen Stadium cave byte */
void mu_slippi_sss_frozen_flip(void);        /* CursorOnHoverStadium Z */
int mu_slippi_sss_lock_in(int stage_behavior);           /* FN_TX_LOCK_IN: -2 random, -1 unset, 0+ pick; 1 sent, 0 refused, -1 held */
int mu_host_button_label(int port, unsigned button_mask, char* out, int n); /* a keyboard port's key for a pad button, for prompts; 0 keeps the GameCube name */
void mu_slippi_sss_find_match(void);                     /* FN_TX_FIND_MATCH (B4, typed code) */
void mu_slippi_sss_run_callback(int stage_behavior);     /* r13-0x5018 lock-in callback */

/* Slippi online menus: online character select (shim/mu_slippi_css.c; hooks in mn/mncharsel.c). */
struct CSSData;
struct HSD_JObj;
int mu_slippi_css_online(void);              /* flag on and major 8 state 0 */
int mu_slippi_css_teams(void);               /* ... and the Teams mode */
void mu_slippi_css_enter(struct CSSData** css, unsigned char* char_chosen, signed char* ctrl_port,
                         unsigned char* scene_request, signed char* name_entry_port,
                         struct HSD_JObj** single_menu_root);   /* SceneLoadCSS */
void mu_slippi_css_poll(void);               /* FetchMatchInfo: B3 per cursor think */
int mu_slippi_css_inputs(unsigned int trigger);   /* HandleInputsOnCSS: 1 = both ready, start */
void mu_slippi_css_text_init(void);          /* LoadCSSText */
int mu_slippi_css_skip_return_sound(void);   /* SkipReturnToCssSound: 1 = skip the voice */
int mu_slippi_css_block_unselect(void);      /* PreventA/BPressCharUnselect */
int mu_slippi_css_block_costume_change(void);   /* PreventColorChange */
int mu_slippi_css_local_ready(void);         /* MSRB local lock-in of the last poll */
int mu_slippi_css_team_idx(void);            /* CSSDT team index (1 red, 2 blue, 3 green) */
void mu_slippi_css_set_team_idx(int team);   /* also the injection byte kept across loads */

/* Slippi online menus: online CSS chat (shim/mu_slippi_chat.c; hooks in mn/mncharsel.c). */
void mu_slippi_chat_enter(void);             /* end of mnCharSel_Scene_OnEnter: C3 */
void mu_slippi_chat_frame(void);             /* end of mnCharSel_Scene_OnFrame: chat listeners */
const MuMatchState* mu_slippi_css_msrb(void);   /* the CSS data table's MSRB (last poll) */
void* mu_slippi_css_slpcss(void);            /* slpCSS symbol of this CSS load, or NULL */
void mu_slippi_css_set_chat_open(int open);  /* CSS data table chat-window byte */
int mu_slippi_css_scene_request(void);       /* mnCharSel_804D6CF6 */
void mu_slippi_css_request_back(void);       /* leave the select as B held does */
int mu_slippi_css_port(void);                /* mnCharSel_804D6CF0 as a byte */
int mu_slippi_css_zelda_icon_reset(void);    /* OnEnter: 1 = apply the OnLoad/OnUnload icon kind */
unsigned mu_slippi_online_load_count(void);  /* online major OnLoad count (mu_slippi_menu.c) */

/* The port's rows in Melee's own menus, Options > Port Settings and Data > Replay (slippi-crt-recomp;
 * shim/mu_port_rows.c, the menu side in mn/mnmain.c). Each opens the host's in-game menu. */
#define MU_PORT_LABEL_IMAGES 33   /* through "All-Star", the last options_label.h cuts a letter from */
typedef struct MuPortLabelImage {
    const unsigned char* pixels;   /* NULL: missing */
    unsigned short width, height;
    unsigned int format;
} MuPortLabelImage;
int mu_port_rows_enabled(void);              /* the host has an in-game menu this session */
void mu_port_rows_open(const char* page);    /* "main" (Port Settings), "replays" (Replay), "lobby", or "lobby@n": opened by controller n (0-3) */
/* A 176x30 IA4 plate label from the game's own label images (whole tiles, 5,632 bytes). */
int mu_port_rows_label(const char* text, const MuPortLabelImage* labels, unsigned int count, unsigned char* out,
                       unsigned int out_size);
/* A description line in the look of `model` (one of the game's one-line descriptions). */
int mu_port_rows_description(const char* text, const unsigned char* model, unsigned int model_size, unsigned char* out,
                             unsigned int out_capacity);

/* Cosmetics (slippi-crt-recomp; shim/mu_cosmetics.c, docs/cosmetics-2026-12-22.md): a match's files as they are loaded,
 * for the host to put a player's own colours over. mu_ftData_cosmetics is in ft/ftdata.c. */
void mu_ftData_cosmetics(int kind, int costume, int player);
void mu_cosmetics_fighter(int kind, int costume, int added, int player, const char* costume_file, void* costume_data,
                          const char* own_file, void* own_root);
void mu_cosmetics_stage(const char* file, void* data);
/* The whole file to load in the stage's place, where its skin is made on a downloaded one; NULL: the disc's (shim/mu_cosmetics.c). */
struct HSD_Archive* mu_cosmetics_stage_file(const char* file);
/* A file the stage reads beside its own (Pokemon Stadium's transformations), whole in memory and not yet an archive:
 * `data` its data block (past its 0x20 header). */
void mu_cosmetics_stage_part(const char* file, void* data);
/* The costumes players added to a fighter: numbers from its vanilla count (gm_GetNumCostumesForCKind) on. A game without
 * one shows neutral. `match`: port is a player of the match, else a door of the select. ckind: a CharacterKind. */
struct HSD_TObj;
struct HSD_JObj;
struct HSD_Archive;
void mu_cosmetics_begin(void);
int mu_cosmetics_base(int match, int port, int ckind, int costume);        /* the vanilla costume to go by; an added one not known here: -1 */
int mu_cosmetics_icon_base(int port, int ckind, int costume);               /* the same for a match's stock icon, asked each frame */
int mu_cosmetics_base_of(int port, const char* file, int added);           /* the same for a fighter being made, by its costume file's name */
int mu_cosmetics_next(int port, int ckind, int costume, int step);         /* the select: X (1), Y (-1) */
/* An added costume's own file, loaded and relocated; NULL: none, or no room. mu_cosmetics_files_clear: a scene begins. */
struct HSD_Archive* mu_cosmetics_file(int port, int kind, const char* file, int added);
void mu_cosmetics_files_clear(void);
/* A player's own copy of the effect file its fighter shares (Fox's and Falco's Reflector), with its skin's colours: made as
 * the fighter is (`second`: Nana, Sheik), and the model of it efLib_Create takes for an effect of that fighter's. */
void mu_cosmetics_effects(int port, int second, const char* costume_file, int costume, int added, int bank);
void* mu_cosmetics_effect(int gfx_id, struct HSD_GObj* owner, void* desc);
/* The stock icon (0) or portrait (1) `tobj` shows, as the player's skin has it. Call it when its animation has put the
 * vanilla costume's picture on it. */
void mu_cosmetics_picture(struct HSD_TObj* tobj, int picture, int match, int port, int ckind, int costume);
/* A match's stock icon, both of a fighter that changes form (form: the internal kind out now). */
/* The select's: a stock icon of the port's own skin in a costume, for Zelda or Sheik; NULL: the disc's. */
struct HSD_ImageDesc* mu_cosmetics_door_icon(int port, int ckind, int costume);
void mu_cosmetics_icon(struct HSD_TObj* tobj, int port, int ckind, int costume, int form);
struct HSD_TObj* mu_cosmetics_tobj(struct HSD_JObj* jobj);                 /* the joint's own picture, or NULL */
int mu_ftData_base(int kind, int costume, int player);                     /* ft/ftdata.c: the vanilla costume a fighter is made with */

/* The YouGame lobby's room on VS mode's select and stage select (slippi-crt-recomp; shim/mu_lobby.c, the
 * screens in mn/mncharsel.c and mn/mnstagesel.c; docs/lobby-design-2026-12-18.md). The host holds the
 * lobby; the select draws the room's ports and sends what the player does there. Field meanings: mu_host.h
 * MuLobbyView. */
typedef struct MuLobbyPortInfo {
    signed char kind;          /* 0 closed, 1 human, 2 CPU, 3 Phillip, 4 sitting out (the player's port kept) */
    signed char character;     /* external id 0-25; -1 none; -2 random */
    unsigned char costume, team, cpu_level, handicap;
    unsigned char mine, busy;  /* busy: the player's status (MuLobbyPort::busy) */
    char name[24];             /* the player's tag (human, sitting out, their own CPU); else empty */
    char tag[20];              /* human: the name tag they chose on the select (the game's text); empty: none */
    unsigned char ready;       /* human: ready (Start on the select) */
    signed char local;         /* 0 this PC's player, 2-4 a guest of this PC (MuLobbyPort::local), -1 another PC's */
    unsigned char color_on, color_r, color_g, color_b;   /* the holder's player colour */
    char practice[33];         /* the event they practise alone (MuLobbyPort::practice); else empty */
    unsigned char asked;       /* a free port of an event's room somebody was asked to: 1 waiting, 2 they said no */
    signed char asked_character;
    unsigned char asked_costume;
    char asked_name[24];
    char adjuster[24];         /* a CPU: another player who has its CPU TYPE window open (MuLobbyPort::adjuster) */
    /* This PC's port: what the player's profile puts on it (MuLobbyPort::wear*): a new serial each time; 0 never. */
    unsigned char wear, wear_pick;
    signed char wear_character;
    unsigned char wear_costume;
    char wear_tag[20];
    unsigned char iron_stocks;     /* Ironman, phase 2: what the port starts the match with (MuLobbyPort's; 0: the rules') */
    unsigned short iron_percent;
    unsigned char sync;            /* File sync: 1 + the percent of the room's files their game has; 0: all, or none synced */
} MuLobbyPortInfo;
/* A port's line of fighters in Ironman (mu_host.h MuIronRow). */
typedef struct MuIronLine {
    unsigned char on;          /* in the run */
    unsigned char out, quit;   /* out of it; gave it up */
    unsigned char count, at;   /* the line's fighters, and the one whose turn it is (count: played through) */
    signed char line[25];      /* external ids; -1: not shown yet */
} MuIronLine;
typedef struct MuLobbyInfo MuLobbyInfo;
struct MuLobbyInfo {
    int event;                 /* the Training CE event the room plays (page * 100 + number); -1: VS mode's room */
    unsigned int rev;
    signed char local_port, hand_port;
    signed char own_port;      /* the player's port in any form (playing, their own CPU, sitting out); -1 none */
    unsigned char ports, phase, teams, can_start;
    unsigned char net;         /* phase 2: 0 played on this PC alone, 1 finding addresses, 2 connecting, 3 failed */
    int stage;
    unsigned int seed;
    MuLobbyPortInfo port[6];
    /* The room's rules (MuLobbyView's rule_*), as GameRules holds them; may_edit: this player may change them. */
    unsigned char rule_mode, rule_time, rule_stocks, rule_handicap, rule_damage, rule_stage_sel, may_edit, is_owner;
    /* Room Rules (MuLobbyView's room_*). */
    unsigned char room_ports, room_editors, room_ports_by, room_set, room_rotation, room_rotation_wins,
        room_stage_choice, room_first_strike, room_spectators, room_joining;
    unsigned char rule_special;   /* the room's game mode (MuLobbyView's): 0 Melee ... 9 Fixed-Camera, 10 War ... 16 Ironman, 17 Smashketball,
                                  * 18 Soccer (these two: rule_mode is 1, rule_stocks the goals to win), 19 King of the Hill (the same, the
                                  * seconds to hold it), 20 Random Knockback, 21 Hazard */
    char room_name[32];   /* the room's name (lobby_state kNameMax 24 bytes), ended by 0 */
    /* Striking (MuLobbyView's strike*). */
    unsigned char strike, strike_mine, strike_left;
    signed char strike_port;
    short strike_cx, strike_cy;   /* the striker's cursor, thousandths; -32768: none (MuLobbyView's) */
    unsigned long long strike_stages;
    unsigned char playing;   /* the room's match holds this player (MuLobbyView's) */
    signed char owner_port;  /* the room owner's port; -1 none */
    unsigned char net_map;   /* MuLobbyView's: a connected lobby match's netplay index -> room port */
    signed char net_port[4];
    unsigned long long random_stages;   /* MuLobbyView's: the room's Random Stage Select list, a bit per stage id; 0 all */
    unsigned char room_set_ps;   /* Room Rules' Set stages: 1 Stadium a starter, FD a counterpick (MuLobbyView's) */
    /* A set under way (MuLobbyView's set_*): its game setup is Slippi's ranked screen (shim/mu_lobby_set.c). */
    unsigned char set_on, set_bans, set_target, set_step_count, set_played;
    signed char set_seat, set_prev;
    signed char set_port[2];
    unsigned char set_wins[2];
    unsigned short set_game;
    unsigned char set_starters[5], set_stages[6];
    unsigned char set_results[19];
    unsigned char set_steps[5][5];
    unsigned long long set_barred;
    unsigned char room_runback, runback_ok;   /* MuLobbyView's: Room Rules' Salty runback; allowed now */
    unsigned char skip_results;               /* MuLobbyView's: Additional Rules' Skip results */
    signed char pick_port;                    /* MuLobbyView's: who picks the stage (-1 anyone), them, the room's stage */
    unsigned char pick_mine;
    short forced_stage;
    unsigned char watch;                      /* MuLobbyView's: the room's match can be watched now */
    /* MuLobbyView's: each side's ports in the set under way; the room's last set's end (its serial, the winning and
     * losing sides' ports, their games won, the winner's first, and the set's target). */
    unsigned char set_mask[2];
    unsigned short set_end_serial;
    unsigned char set_end_mask[2];
    unsigned char set_end_wins[2];
    unsigned char set_end_target;
    signed char set_local_port[2];   /* MuLobbyView's: each set seat's room port played on this PC; -1 none */
    signed char match_port;          /* MuLobbyView's: the port of this PC's first human in the match; -1 none */
    unsigned char menus;             /* MuLobbyView's: somebody else is changing the match: Start is refused */
    /* The select's free ports (MuLobbyView's): a controller here nobody plays with; the ports the controllers that
     * pressed START look at (-1 none) and who they play as; the port whose profile window is open (-1 none). */
    unsigned char spare;
    signed char choose_port[4];
    char choose_name[4][24];
    signed char profile_port;
    /* Game mode Ironman (MuLobbyView's iron_*): its settings, the run, the last run's end, who here may give it up. */
    unsigned char iron_loser, iron_hidden, iron_count;
    unsigned char iron_started, iron_end_how, iron_win, iron_lose, iron_forfeit;
    unsigned short iron_serial, iron_end_serial, iron_end_run;
    MuIronLine iron[6];
    unsigned char iron_keep_stocks, iron_keep_percent;   /* who is alive at a match's end keeps theirs */
    /* Everyone picks their own line (MuLobbyView's): the setting, whether they do now, bits per port; how many each has. */
    unsigned char iron_pick, iron_picking, iron_done, iron_mine, iron_known;
    unsigned char iron_picked[6];
    unsigned char iron_left_stocks[6];    /* what a port starts its next match with, when not afresh (0, 0) */
    unsigned short iron_left_percent[6];
};
int mu_lobby_info(MuLobbyInfo* out);           /* 1 while this player is in a lobby room */
/* A connected lobby match's ports (shim/mu_lobby_match.c): mu_lobby_net_load reads the room's map at the online
 * match's start (1 when there is one); mu_lobby_net_port gives a netplay player index's game port (the index itself
 * outside a lobby match, so Slippi's own matches are as before). */
int mu_lobby_net_load(void);
int mu_lobby_net_port(int net_index);
int mu_lobby_net_kept(void);   /* the last online lobby match played on the room's ports */
void mu_lobby_pick(int port, int character, int costume, int team);
/* The lobby's profiles (MuHostApi::lobby_profile): the profile window of the player of this PC on `port`, over the
 * room's select (1 when it opens; MuLobbyInfo::profile_port while it is up); and once a frame of the menus, the save's
 * name tags to the profile maker and the tags made there into the save. */
int mu_lobby_profile_open(int port);
void mu_lobby_tags_frame(void);
void mu_lobby_seat(int port, int action, int cpu_level);   /* 0 take, 1 leave (sit out), 2 close, 3 CPU, 4 tab,
                                                            * 6 a guest leaves */
void mu_lobby_ready(int port, int on);   /* Start on the select (1): port's player ready (this PC's player or a
                                          * guest); B (0): not ready. port -1: this PC's player */
/* Lobby matches: the player colour of game port `port` (the room's port in a lobby match). 1 and r, g, b when it has
 * one (Team Battle keeps the team colours: 0); 0 outside lobby matches and lobby selects. */
int mu_player_color(int port, unsigned char* r, unsigned char* g, unsigned char* b);
/* The running match is Team Battle (gm_8016B168): the player colour stays off in it whatever the lobby's view says. */
int mu_lobby_match_teams(void);
/* The player colour on a model: every material's colour (diffuse) under `jobj` (an HSD_JObj*) set to port's colour;
 * 0 and nothing changed when the port has none (mu_player_color). */
int mu_player_color_jobj(void* jobj, int port);
/* The same on one draw object only: the `index`th DObj of joint `jobj` (an HSD_JObj*), not its children, at `scale`
 * of 255 (255: the colour itself; 51: the name tag's plate, as vanilla's port plates). */
int mu_player_color_dobj(void* jobj, int port, int index, int scale);
/* The select door's port colour on its background joint `jobj` (an HSD_JObj*): its TEV light and dark colours from
 * port's colour at vanilla's ratio (dark = light less 0.3 a channel); 0 when the port has none. */
int mu_player_color_door(void* jobj, int port);
/* The colour for the shield (the TEV colour efSync_Spawn takes, 0xRRGGBB): the player colour, a dark one lightened so
 * the bubble shows; -1 when the port has none. */
int mu_player_color_shield(int port);
/* The room ports (bits 0-3) this PC's guests play on in the lobby room (MuLobbyPort::local >= 2); 0 with no lobby. */
int mu_lobby_guest_ports(void);
/* Watching the room's match (host lobby_watch.h): the select leaves for it. The replay player then plays its stream:
 * mu_replay_on() is 1 from the next mu_replay_abi_refresh until the watched game's scene ends. */
void mu_lobby_watch(void);
void mu_lobby_spectate(int pressed);
/* Training CE (shim/mu_training_ce.c): TM-CE rewritten natively. set: the 1P menu's Training CE row chose the next
 * Training (1) or another row did (0); match: Training's match begins (1) or ends (0); frame_begin: each engine
 * frame (gm/gmscene.c), the Lab's controls. */
void mu_training_ce_set(int on);
int mu_training_ce_on(void);
#include "mu_contest.h"    /* the contest of single-player modes (shim/mu_contest.c) */
#include "mu_practice.h"   /* solo practice from a lobby (shim/mu_practice.c) */
#include "mu_event_room.h"   /* a lobby's players in an event (shim/mu_lobby.c) */
#include "mu_event_online.h"   /* an event with players on other PCs (training_ce/shim/mu_event_online.c) */
void mu_training_ce_match(int entering);
void mu_training_ce_frame_begin(void);
/* Training CE's hooks in the decomp (Training Mode CE 1.4 natively, sourceport/game/training_ce; the sites are
 * Melee Unlocked's, kept to TM-CE's own lines). Each site checks mu_tmce_active() first, so with Training CE off
 * the game runs as vanilla. */
extern int mu_tmce_stadium_override;         /* gr/grpstadium.c: the Lab picks the next transformation */
extern int mu_tmce_stadium_transformation;
void mu_tmce_boot(void);                     /* gm/gm_1A3F.c mode load: TCE's eventMenu.dat, OnFileLoad, OnBoot */
void mu_tmce_on_scene_change(void);          /* TM-CE OnSceneChange / OnStartMelee hooks */
void mu_tmce_on_start_melee(void);
int mu_tmce_active(void);                    /* on and loaded: the hooks run */
int mu_tmce_ev_apart(void);                  /* an event's players practise side by side: no hits, pushes or taken ledges
                                              * between them (training_ce/shim/mu_tmce_event.c) */
void mu_replay_abi_refresh(void);   /* ask the host again whether a replay plays (a watched game comes or went) */
void mu_lobby_stage_back(void);                 /* B on the room's stage select */
void mu_lobby_set_step(int port, int index, int stage0, int stage1, int count);   /* a set's step on Slippi's ranked screen,
                                                                                 * by the seat on room port `port` */
/* A lobby room's set on Slippi's ranked game setup screen, in the room's stage select scene (shim/mu_lobby_set.c,
 * mn/mnstagesel.c): wanted while the room sets up a set's game with this player in it. */
int mu_lobby_set_wanted(void);
void mu_lobby_set_enter(void);
void mu_lobby_set_frame(void);
void mu_lobby_set_exit(void);
struct MuMatchState;
const struct MuMatchState* mu_lobby_set_match_state(void);   /* the two players' names, for the screen's header */
void mu_lobby_stage(int stage);                /* internal stage id; -1 random */
void mu_lobby_teams(int on);
void mu_lobby_match_end(int winners, int last, int quit);   /* winners: the winning ports, one bit each; 0 not known. quit: the
                                                     port of the player who quit (L+R+A+Start); -1 none */
int mu_gmvs_last_quitter(void);   /* gm/gmvs.c: who ended the last match with L+R+A+Start, by game slot; -1 none */
int mu_lobby_stage_strike(void);    /* the select's: the room's Stage Selection is Strike (rule_stage_sel 5) */
void mu_lobby_set_stage_strike(int on);
int mu_lobby_skip_results(void);   /* a lobby match goes straight back to the select (Additional Rules' Skip results) */
int mu_lobby_match_forms_set(void);    /* this VS match is the room's: Zelda or Sheik was chosen on the select, a held A changes nobody */
int mu_lobby_skip_results_now(void);   /* this VS match is the room's (online or on this PC) and Skip results is on */
void mu_lobby_set_skip_results(int on);
int mu_lobby_runback_ok(void);      /* a lobby room's Salty runback is allowed now (off in a set by default) */
/* The player's status, shown on their door to the others (MuLobbyPort::busy's numbers). */
enum { MU_LOBBY_ST_HERE = 0, MU_LOBBY_ST_RULES = 1, MU_LOBBY_ST_ROOM_RULES = 6, MU_LOBBY_ST_NAMETAG = 8 };
/* The rules screen in a lobby room (mn/mnmainrule.c): the room's rows after vanilla's, from the select. */
int mu_lobby_rules_screen(void);       /* the rules screen was opened over a lobby room's select */
int mu_lobby_may_edit_rules(void);     /* this player may change the room's rules */
void mu_lobby_open_menu(const char* page);   /* our in-game menu over the game ("main", "ai"); 0: none here */
int mu_lobby_menu_here(void);
void mu_lobby_status(int status);
void mu_lobby_status_at(int status, int adjusts);   /* adjusts: 1 + the port whose CPU TYPE window is open; 0 none */
void mu_lobby_rules(int mode, int time, int stocks, int handicap, int damage, int stage_sel);
/* The rules screen's Random Stage Select to the room (a bit per stage id; 0: every stage). */
void mu_lobby_random_stages(unsigned long long stages);
/* In a lobby room with a random list: 1 when Random may pick stage id `stage`, 0 when not; -1 not in a room or no
 * list (the game's own Random Stage Select). gm/gm_1601.c gm_80164330. */
int mu_lobby_random_stage(int stage);
/* Room Rules' rows, packed as MU_LOBBY_ROOM_RULES's a. */
void mu_lobby_room_rules(unsigned int packed, int runback);
/* The select's Game mode window: the room's game mode (MuLobbyInfo::rule_special) and Team Battle. */
void mu_lobby_game_mode(int special, int teams);
/* Game mode Ironman with its settings. */
void mu_lobby_ironman(int teams, int loser, int hidden, int count, int keep_stocks, int keep_percent, int pick);
/* A player of this PC picks their line: what 1 adds `character`, 2 takes back, 3 fills up at random, 4 confirms. */
void mu_lobby_iron_pick(int port, int what, int character);
void mu_lobby_kept(int port, int stocks, int percent);                /* before mu_lobby_match_end: a port still alive */
/* Ironman, back from the room's match (shim/mu_lobby_match.c): tells the room what those still alive have left. */
struct MatchEnd;
void mu_lobby_match_kept(const struct MatchEnd* end, int winners, int quit);
/* A room's Sudden Death was set up from `end`, the tie (after gm_SetupSuddenDeath; locally before it). */
void mu_lobby_match_tie(struct StartMeleeData* data, const struct MatchEnd* end);
void mu_lobby_forfeit(int port);                                      /* Ironman: the player on `port` gives the run up */
void mu_lobby_name_tag(int port, const char* text);
/* A player's or room's name made safe for the game's text encoder (HSD_SisLib_803A67EC): it knows letters, digits and
 * space , " ' - . : only, and reads any other byte as a Shift JIS lead, eating the string's end. Others become '-'. */
void mu_lobby_text_safe(char* out, const char* in, int size);   /* the name tag chosen on the player's port; NULL: none */
/* A lobby room's online match (shim/mu_online.c, once Slippi's setup is read): the room's rules and game mode. */
void mu_lobby_match_setup(struct StartMeleeData* data);
/* A room's match with every player on this PC (gmVsMelee_EnterVs, and EnterSuddenDeath before the tie is set up): the
 * room's game mode; the rest of the match is vanilla's own setup. */
void mu_lobby_match_local(struct StartMeleeData* data, int sudden_death);
/* War Mode (shim/mu_war.c): a lost stock goes to an opponent. The match's rules carry the mode (mu_war_rules). */
struct StartMeleeRules;
void mu_war_rules(struct StartMeleeRules* rules, int on);
void mu_war_match_start(const struct StartMeleeRules* rules);
int mu_war_now(void);
void mu_war_hit(int attacker, int victim);
void mu_war_stock_lost(int slot);
void mu_war_settle(void);
int mu_war_waiting(int slot);   /* lost a stock that has not gone to anyone yet */
void mu_war_letters(void);      /* the word LAST, made once as the match display is */
void mu_war_last_draw(float x, float y, float size, float alpha, int enter);
void mu_stock_fly(int from, int to, int had);   /* if/ifstock.c: the lost stock's way to its new row */
void mu_if_plus_one(int slot);                  /* if/if_2F72.c */
void mu_player_back_in(int slot);   /* pl/player.c */
/* The stage as the match started with it (gr/ground.c): what it made goes, then its setup runs again. */
void mu_Ground_Clear(void);
void mu_Ground_Again(void);
void mu_grZakoGenerator_Clear(void);
void mu_grStadium_Leave(void);
void mu_grStadium_Left(void);
void mu_grIzumi_Leave(void);
struct MapCollData;
void mu_mpLibLoadAgain(struct MapCollData* coll_data);   /* mp/mplib.c */
/* Tennis Mode (shim/mu_tennis.c): the last side standing scores, then the match's start again. Carried as War Mode is. */
void mu_tennis_rules(struct StartMeleeRules* rules);
void mu_tennis_match_start(const struct StartMeleeRules* rules);
void mu_tennis_spawned(void);
void mu_tennis_died(int slot);
int mu_tennis_between(void);
void mu_tennis_frame(void);
int mu_tennis_out(int slot);   /* knocked out: no respawn until the next point */
int mu_tennis_won(void);   /* a side won: the match is over (gm_GetMatchOutcome) */
int mu_tennis_song(void);   /* the advantage's song is playing */
struct MatchEnd;
void mu_tennis_standings(struct MatchEnd* end, int teams);   /* the tennis score as the standings' (gm_1601.c) */
int mu_tennis_made(int score, int* won);   /* a standing's, to compare: the last 4 bits are the points (3: 40, 4: Ad, 8: won) */
int mu_tennis_shown(int score);   /* a standing's score as it is shown: the points in Tennis Mode, else as it is */
/* Hazard Mode (shim/mu_hazard*.c): Tennis Mode's match, where whoever was knocked out puts a piece into the stage before
 * the next point. */
struct Fighter;
struct MapCollData;
void mu_hazard_rules(struct StartMeleeRules* rules);
int mu_hazard_now(void);
int mu_hazard_placing(void);   /* the pause in which pieces are put down */
void mu_hazard_input(struct Fighter* fp);   /* ft/fighter.c: the pad of someone who is placing, before it is shut out */
struct MapCollData* mu_hazard_lines(struct MapCollData* own);   /* gr/ground.c: the stage's lines with the pieces' at the end */
struct Item;
int mu_tennis_first(void);   /* gm/gmvs.c, before the match's own Ready: 1, pieces are put down first */
int mu_hazard_touch(int line, void** hit);   /* gr/ground.c: a line someone touches */
int mu_hazard_item(struct Item* item);   /* it/item.c, through mu_volley_item */
/* Tag Mode (shim/mu_tag.c) and Turbo Mode (shim/mu_turbo.c), the Akaneia Build's. Carried as War Mode is. */
void mu_tag_rules(struct StartMeleeRules* rules);
void mu_tag_match_start(const struct StartMeleeRules* rules);
int mu_tag_now(void);
void mu_tag_spawned(void);
struct ColorOverlay* mu_tag_overlay(const struct Fighter* fp, struct ColorOverlay* game);   /* the heat's tint */
void mu_turbo_rules(struct StartMeleeRules* rules);
void mu_turbo_match_start(const struct StartMeleeRules* rules);
int mu_turbo_rules_on(const struct StartMeleeRules* rules);
int mu_turbo_now(void);
void mu_turbo_spawned(void);
/* Random Knockback (shim/mu_knockback.c), Smash Remix's. Carried as War Mode is. */
void mu_knockback_rules(struct StartMeleeRules* rules);
void mu_knockback_match_start(const struct StartMeleeRules* rules);
int mu_knockback_rules_on(const struct StartMeleeRules* rules);
int mu_knockback_angle(const struct Fighter* fp, int angle);   /* ft/ftcoll.c: a move's, when it sets its hitbox or throw */
/* Volleyball Mode (shim/mu_volley.c, mu_volley_ball.c), the Akaneia Build's. Carried as War Mode is. */
void mu_volley_rules(struct StartMeleeRules* rules);
void mu_volley_rules_one(struct StartMeleeRules* rules);   /* one game to 11 is the match */
int mu_volley_here(void);           /* its court is among this PC's files */
int mu_volley_points(int slot, int* won);   /* the last game's, of that player's side */
void mu_volley_match_start(const struct StartMeleeRules* rules);
int mu_volley_now(void);
int mu_volley_won(void);
int mu_volley_grkind(int grkind);   /* the court's code and file while it is on, else the stage's own */
int mu_volley_song(int song);
void mu_volley_place(int slot);
void mu_volley_standings(struct MatchEnd* end, int teams);
int mu_volley_shown(int score);
void mu_volley_sounds(void);
const void* mu_volley_script(int sound);
struct Article;
struct Item;
struct SpawnItem;
struct HSD_GObj;
int mu_volley_article(struct Article* article, int kind);
int mu_volley_item(struct Item* item);
struct HSD_GObj* mu_volley_item_create(struct SpawnItem* spawn);
extern struct StageData mu_volley_StageData;
int mu_volley_deal(signed char* sides);   /* the two sides, by port or team, for each mode with sides; how many play */
/* Smashketball and Soccer (shim/mu_hoops.c, mu_hoops_ball.c), Smash Remix's. Volleyball Mode's functions of the same names
 * ask these. */
void mu_hoops_rules(struct StartMeleeRules* rules, int kind, int goals);   /* 1 Smashketball, 2 Soccer */
int mu_hoops_here(int kind);
int mu_hoops_goals(int slot, int* won);   /* of that player's side */
void mu_hoops_match_start(const struct StartMeleeRules* rules);
int mu_hoops_now(void);
int mu_hoops_won(void);
void mu_hoops_over(void);
int mu_hoops_grkind(int grkind);
int mu_hoops_place(int slot);
void mu_hoops_standings(struct MatchEnd* end, int teams);
int mu_hoops_shown(int score);
void mu_hoops_sounds(void);
const void* mu_hoops_script(int sound);
int mu_hoops_article(struct Article* article, int kind);
int mu_hoops_item(struct Item* item);
extern struct StageData mu_hoops_StageData;
/* King of the Hill (shim/mu_hill.c, mu_hill_hud.c). Volleyball Mode's functions of the same names ask these. */
void mu_hill_rules(struct StartMeleeRules* rules, int seconds);   /* to hold the hill */
void mu_hill_match_start(const struct StartMeleeRules* rules);
int mu_hill_now(void);
void mu_hill_spawned(void);
void mu_hill_hud_make(void);   /* if/ifstock.c: its icons and clocks in the stock row's place */
int mu_hill_won(void);
void mu_hill_standings(struct MatchEnd* end, int teams);
int mu_hill_shown(int score);
/* The contest's own stage (shim/mu_contest_stage.c): the first three are asked by Volleyball Mode's of the same names. */
int mu_contest_grkind(int grkind);
int mu_contest_song(int song);
int mu_contest_place(int slot);
struct MapCollData* mu_contest_lines(struct MapCollData* file);
int mu_contest_target(struct HSD_GObj* item);
extern struct StageData mu_contest_StageData;
#define MU_VOLLEY_SOUND_BYTES 0x48000   /* audio memory for its sounds (190 KB) and Smashketball's (90 KB) */
int mu_item_strikes(const void* item);   /* its live hit is no projectile's */
/* Its score board (shim/mu_tennis_board.c) takes the match display's place while it is up: how much of the display
 * shows, 1 all to 0 none. mu_alpha_scale multiplies every material's (mobj.c) and letter's (hsd_3A76.c) opacity while
 * something is drawn at less than full; 1 at all other times. */
float mu_tennis_hud(void);
extern float mu_alpha_scale;
/* The lobby match's game mode while VS mode runs it (MuLobbyInfo::rule_special); 0 otherwise. The game's checks for
 * Stamina and Super Sudden Death ask it besides the game mode. Cleared on the select. */
int mu_lobby_special_now(void);
void mu_lobby_special_clear(void);
/* A lobby match: the name tag slot's player chose on the select, shown over their fighter (ifnametag.c, player.c);
 * NULL: none (or not a lobby match). */
char* mu_lobby_match_tag(int slot);
int mu_lobby_match_now(void);   /* a lobby room's match is running (or just ended, before the select) */
void mu_lobby_strike(int stage);   /* the striking side hides a stage (Slippi's stage id) */
void mu_lobby_strike_cursor(int x, int y);   /* the striker's cursor, thousandths of the stage select's units */
const MuLobbyInfo* mu_lobby_now(void);   /* the select's last copy of the lobby view; NULL outside a lobby room */
void mu_lobby_screen(int screen);              /* 0 none, 1 select, 2 stage select, 3 match */
/* This VS session's select is a lobby room's: set by the select, read by the stage select. */
void mu_lobby_set_mode(int on);
int mu_lobby_mode(void);
/* shim/mu_online.c: the lobby's online match, read from the host's match state once the players' games
 * have connected. 1: ready (its game info written into `data`, the match armed for `input_port`), 0: not
 * yet, -1: the connection failed. mode: 2 Direct (free for all), 3 Teams. */
int mu_online_lobby_ready(struct StartMeleeData* data, int mode, int input_port);
/* A tie in a networked lobby match: arms Sudden Death as another online game on the same connection. 1 armed (go to
 * Sudden Death), 0 could not (go to the results), -1 the match was not online (vanilla's Sudden Death is fine). */
struct MatchEnd;
int mu_online_lobby_again(const struct MatchEnd* tie);   /* tie NULL: a runback */
void mu_lobby_again(void);
void mu_lobby_player(int port, int action);   /* the room's owner: 0 kick port's player, 1 make them leader */
/* Online > Lobby (shim/mu_slippi_menu.c's rows; the host call in shim/mu_lobby.c). */
enum { MU_LOBBY_OP_STATUS = 0, MU_LOBBY_OP_CREATE = 1, MU_LOBBY_OP_JOIN = 2, MU_LOBBY_OP_LEAVE = 3,
       MU_LOBBY_OP_GO = 4 /* the lobby's screen sent the player to their room's select (once) */,
       MU_LOBBY_OP_BACK = 5 /* backed out of the room's select: leave the room (nonzero if in one) */ };
enum { MU_LOBBY_ST_NONE = 0, MU_LOBBY_ST_OPENING = 1, MU_LOBBY_ST_OPEN = 2, MU_LOBBY_ST_STOPPED = 3 };
typedef struct MuLobbyMenuInfo {
    unsigned char state, players, in_room, signed_in;
    char code[8];
    char message[96];
} MuLobbyMenuInfo;
int mu_lobby_menu_available(void);             /* the host has the lobby */
int mu_lobby_menu(int op, const char* code, MuLobbyMenuInfo* out);   /* nonzero: done (STATUS: always) */
/* The online menu's own rows (Lobby, and the lobby page's): a label made from the game's letters (`which`
 * picks its picture slot, 0-4) and the description line; NULL for Slippi's own rows. The serial goes up
 * each time the hovered row's line changes (the menu then shows it again). */
const char* mu_slippi_menu_row_label(int row, int* which);
const char* mu_slippi_menu_row_text(int row);
unsigned mu_slippi_menu_text_serial(void);


#endif
