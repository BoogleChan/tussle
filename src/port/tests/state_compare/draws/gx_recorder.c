/* The real game's draws, written to a file: linked into a private copy of melee_game.dll (record.py), never the shipped
 * one. mu_entry.c is compiled with its entry renamed; this one hands the game a copy of the host's table whose
 * gx_fifo is read on its way. GXD=<file> GXD_FRAMES=from:to:step. EFFECTS=<file>: every particle effect the game starts
 * (frame, bank, number, and the functions that asked for it: effect_starts.py). SOUNDS=<file>: every sound and song the game
 * starts, stops and changes (sound_starts.py). TAGS=<file>: tag_trace.c. SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include <stdarg.h>
#include "gx_draws.h"
#include "mu_host.h"

int32_t mu_game_entry_real(const MuHostApi* host, MuGameApi* game);
static const MuHostApi* real;
static MuHostApi table;
static Gxd g;
static int32_t next_frame = -1000, stop_at = 1 << 30;
static FILE *effects, *tags, *sounds;
void mu_tag_trace(void* file, int frame);
void mu_tag_line(void* f, int frame, int slot, int shown, float x, float y, int timer) { fprintf(f, "%d %d %d %.2f %.2f %d\n", frame, slot, shown, x, y, timer); }

void mu_camera_line(void* f, int frame, const float* v) { fprintf(f, "camera %d %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f\n", frame, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8]); }

/* Camera_RequestQuake says so as it is asked for a shake: the frame, the kind (0 loop, 1 small, 2 medium, 3 large), and
 * the functions that asked. */
void __wrap_mu_trace_native_quake_request(int kind, int have) {
    void* at[8]; int i, n; (void)have;
    if (!tags) return;
    n = CaptureStackBackTrace(2, 8, at, NULL);
    fprintf(tags, "quake %d %d", (int)next_frame, kind);
    for (i = 0; i < n; i++) fprintf(tags, " %llx", (unsigned long long)(uintptr_t)at[i]);
    fputc('\n', tags);
}

/* hsd_8039F05C says so as it is asked for a generator (linked with --wrap). */
void __wrap_mu_trace_native_generator(const char* phase, int link, int bank, int index, int limit) {
    void* at[10]; int i, n; (void)limit;
    if (!effects || phase[0] != 'e' || phase[1] != 'n') return;
    n = CaptureStackBackTrace(1, 10, at, NULL);
    fprintf(effects, "%d %d %d %d", (int)next_frame, link, bank, index);
    for (i = 0; i < n; i++) fprintf(effects, " %llx", (unsigned long long)(uintptr_t)at[i]);
    fputc('\n', effects);
}
/* The sound driver's calls (linked with --wrap): what lbaudio_ax.c asks of it, the voice it got, and who asked. */
static void sound_line(int deep, const char* fmt, ...) {
    void* at[12]; int i, n; va_list a;
    if (!sounds) return;
    fprintf(sounds, "%d ", (int)next_frame);
    va_start(a, fmt); vfprintf(sounds, fmt, a); va_end(a);
    n = deep ? CaptureStackBackTrace(2, 12, at, NULL) : 0;
    for (i = 0; i < n; i++) fprintf(sounds, " %llx", (unsigned long long)(uintptr_t)at[i]);
    fputc('\n', sounds);
}
int __real_HSD_AudioSFXStartParam(int id, uint8_t volume, uint8_t pan, int track, int channel);
int __wrap_HSD_AudioSFXStartParam(int id, uint8_t volume, uint8_t pan, int track, int channel) {
    const int v = __real_HSD_AudioSFXStartParam(id, volume, pan, track, channel);
    sound_line(1, "start %d %d %d %d %d %d", id, volume, pan, track, channel, v);
    return v;
}
_Bool __real_HSD_AudioSFXKeyOff(int v);
_Bool __wrap_HSD_AudioSFXKeyOff(int v) { const _Bool r = __real_HSD_AudioSFXKeyOff(v); if (r) sound_line(1, "off %d", v); return r; }
void __real_HSD_AudioSFXKeyOffTrack(int t);
void __wrap_HSD_AudioSFXKeyOffTrack(int t) { sound_line(0, "offtrack %d", t); __real_HSD_AudioSFXKeyOffTrack(t); }
void __real_HSD_AudioSFXKeyOffAll(void);
void __wrap_HSD_AudioSFXKeyOffAll(void) { sound_line(1, "offall"); __real_HSD_AudioSFXKeyOffAll(); }
_Bool __real_HSD_AudioSFXSetPan(int v, uint8_t pan);
_Bool __wrap_HSD_AudioSFXSetPan(int v, uint8_t pan) { const _Bool r = __real_HSD_AudioSFXSetPan(v, pan); if (r) sound_line(0, "pan %d %d", v, pan); return r; }
_Bool __real_HSD_AudioSFXSetVolumeEx(int32_t v, uint8_t volume);
_Bool __wrap_HSD_AudioSFXSetVolumeEx(int32_t v, uint8_t volume) { const _Bool r = __real_HSD_AudioSFXSetVolumeEx(v, volume); if (r) sound_line(0, "volume %d %d", v, volume); return r; }
_Bool __real_HSD_AudioSFXSetPitchFid(int32_t v, int16_t pitch);
_Bool __wrap_HSD_AudioSFXSetPitchFid(int32_t v, int16_t pitch) { const _Bool r = __real_HSD_AudioSFXSetPitchFid(v, pitch); if (r && pitch) sound_line(0, "pitch %d %d", v, pitch); return r; }
_Bool __real_HSD_AudioPStreamStartChParam(const char* path, uint8_t volume, int track);
_Bool __wrap_HSD_AudioPStreamStartChParam(const char* path, uint8_t volume, int track) { sound_line(1, "song %s %d %d", path, volume, track); return __real_HSD_AudioPStreamStartChParam(path, volume, track); }
_Bool __real_AXDriverStop(void);
_Bool __wrap_AXDriverStop(void) { sound_line(1, "nosong"); return __real_AXDriverStop(); }
void __real_HSD_SynthSFXUpdateAllVolume(int volume, uint16_t fade, int channel);
void __wrap_HSD_SynthSFXUpdateAllVolume(int volume, uint16_t fade, int channel) { sound_line(0, "group %d %d %d", channel, volume, fade); __real_HSD_SynthSFXUpdateAllVolume(volume, fade, channel); }
static const uint8_t* game_mem(uint32_t phys, uint32_t size) {
    static uintptr_t lo, hi;   /* the last region found readable */
    const uintptr_t a = 0x80000000u + (uintptr_t)phys;
    if (a >= lo && a + size <= hi) return (const uint8_t*)a;
    { MEMORY_BASIC_INFORMATION m;
      if (!VirtualQuery((void*)a, &m, sizeof m) || m.State != MEM_COMMIT || (m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
      lo = (uintptr_t)m.BaseAddress; hi = lo + m.RegionSize; }
    return a + size <= hi ? (const uint8_t*)a : 0;
}
static void fifo(const uint8_t* data, uint32_t size) { gxd_feed(&g, data, size); real->gx_fifo(data, size); }
static void frame_input(int32_t f, MuReplayFrame* out) { next_frame = f; real->replay_frame(f, out); }
static void frame_done(void) {   /* the frame's draws are in; the ones after its copy belong to the next */
    if (real->frame_overlay) real->frame_overlay();
    g.on = 0;
    if (tags) mu_tag_trace(tags, (int)next_frame);
    if (next_frame > stop_at) { if (effects) fclose(effects); if (tags) fclose(tags); if (sounds) fclose(sounds); if (g.out) fclose(g.out); g.out = 0; real->log("draw recorder: done"); ExitProcess(0); }
}
/* The game reads its input for frame f, moves everything, then draws it: a frame's draws start at the first
 * command after that input. */
static void fifo_start(const uint8_t* data, uint32_t size) {
    if (next_frame != g.frame) gxd_begin(&g, next_frame);
    fifo(data, size);
}
__declspec(dllexport) int32_t mu_game_entry(const MuHostApi* host, MuGameApi* game) {
    const char* path = getenv("GXD");
    int from, step;
    if (!host || host->version != MU_HOST_API_VERSION || (!path && !getenv("EFFECTS") && !getenv("TAGS") && !getenv("SOUNDS"))) return -1;
    if (getenv("EFFECTS")) effects = fopen(getenv("EFFECTS"), "w");
    if (getenv("SOUNDS")) sounds = fopen(getenv("SOUNDS"), "w");
    if (getenv("TAGS")) tags = fopen(getenv("TAGS"), "w");
    real = host; table = *host;
    if (path) { gxd_init(&g, game_mem, path); if (!g.out) return -1; }
    if (getenv("GXD_FRAMES")) sscanf(getenv("GXD_FRAMES"), "%d:%d:%d", &from, &stop_at, &step);
    if (path) table.gx_fifo = fifo_start;
    table.replay_frame = frame_input; table.frame_overlay = frame_done;
    return mu_game_entry_real(&table, game);
}
