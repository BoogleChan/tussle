/* Training CE's event menu: its television and controller play the event's recorded example, and the pictures it needs off the
 * disc (mu_event_menu.h).
 *
 * - The example is a recording of the event itself, made with scripted controllers (tools/event_clips/), played and drawn by
 *   the program's replay viewer (mu_event_host.c). The television stays shut until it is ready.
 * - The select's icons and tags come off the disc while the menu runs: a batch of reads goes into a buffer of ours, never into
 *   the scene's memory (a scene may end while the disc is still turning), and is looked at once it is all there.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include <string.h>
#include <dolphin/dvd.h>
#include <dolphin/gx.h>
#include <dolphin/os.h>
#include <melee/lb/lbfile.h>
#include <melee/sc/types.h>
#include <mu_native.h>
#include <mu_work.h>
#include <sysdolphin/baselib/archive.h>
#include <sysdolphin/baselib/devcom.h>
#include <sysdolphin/baselib/dobj.h>
#include <sysdolphin/baselib/mobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/memory.h>
#include <sysdolphin/baselib/tobj.h>
#include <mu_event_demos.h>
#include <mu_event_words.h>
#include "mu_event_menu.h"
#include "mu_menu_kit.h"

enum { JOBS = 4, ROOM = 0x440000 };
enum { NONE, READING, THERE, MADE, FAILED };
enum { ICONS = 26, ICON_PX = 24 * 24 / 2, TAG_W = 72, TAG_H = 28 };

typedef struct {
    int state;
    u8* data;
    u32 size;
    HSD_Archive archive;
} File;

/* What the disc is asked for. It writes here whatever becomes of the menu. */
static struct {
    _Alignas(32) u8 room[ROOM];
    struct { File* to; u32 at, size; } job[JOBS];
    int jobs;
    u32 used;
    volatile int left, bad;
}* r_at;   /* outside the library: mu_work.h */
#define R (*r_at)

/* The character select's own pictures, copied out of its files once. */
static struct {
    _Alignas(32) u8 icon[ICONS][ICON_PX];
    _Alignas(32) u8 color[ICONS][32], grey[ICONS][32];
    _Alignas(32) u8 tag[3][TAG_W * TAG_H];
    File icons, tags;
} Q;

MU_WORK(event_stage, r_at)
MU_EXCLUSIONS(event_stage, MU_EXCLUDE(r_at), MU_EXCLUDE(Q))

/* ---- the disc ---- */

static void read_done(int request, uintptr_t args, void* buffer, bool cancelled)
{
    (void) request;
    (void) args;
    (void) buffer;
    R.bad |= cancelled;
    R.left--;
}

/* A file into `to` once me_stage_step finds it there. */
static void want(File* to, const char* name)
{
    u32 size = 0;
    int entry;
    if (to->state != NONE || R.jobs >= JOBS) {
        return;
    }
    entry = DVDConvertPathToEntrynum(lbFileGetFullName(name));
    if (entry != -1) {
        size = (u32) lbFile_8001634C(entry);
    }
    if (entry == -1 || size == 0 || OSRoundUp32B(size) > ROOM) {
        OSReport("event menu: %s can't be read\n", name);
        to->state = FAILED;
        return;
    }
    if (R.used + OSRoundUp32B(size) > ROOM) {
        return;   /* when the ones before are through */
    }
    to->state = READING;
    to->size = size;
    R.job[R.jobs].to = to;
    R.job[R.jobs].at = R.used;
    R.job[R.jobs].size = size;
    R.jobs++;
    R.left++;
    HSD_DevComRequest(entry, 0, (uintptr_t) &R.room[R.used], OSRoundUp32B(size), 0x21, 1, read_done, 0);
    R.used += OSRoundUp32B(size);
}

static void reads_through(void)
{
    int i;
    if (R.jobs == 0 || R.left > 0) {
        return;
    }
    for (i = 0; i < R.jobs; i++) {
        File* f = R.job[i].to;
        if (f == NULL) {   /* nobody waits for it any more */
            continue;
        }
        f->data = R.bad ? NULL : HSD_MemAlloc(OSRoundUp32B(f->size));
        if (f->data == NULL) {
            f->state = FAILED;
            continue;
        }
        memcpy(f->data, &R.room[R.job[i].at], R.job[i].size);
        f->state = THERE;
    }
    R.jobs = R.bad = 0;
    R.used = 0;
}

static void file_free(File* f)
{
    if (f->data != NULL) {
        HSD_Free(f->data);
    }
    memset(f, 0, sizeof *f);
}

static int parsed(File* f)   /* 1 the moment it has come and is an archive */
{
    if (f->state != THERE) {
        return 0;
    }
    f->state = HSD_ArchiveParse(&f->archive, f->data, f->size) == -1 ? FAILED : MADE;
    return f->state == MADE;
}

static u32 word_at(const u8* p) { return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3]; }

static u8* follow(const u8* p)   /* a pointer in a parsed file */
{
    return p != NULL && word_at(p) != 0 ? (u8*) MU_Z(word_at(p)) : NULL;
}

/* ---- the select's pictures ---- */

static const u8* nth_joint(const u8* j, const u8* m, int* n, const u8** mat)   /* HSD_Joint and HSD_MatAnimJoint, side by side */
{
    for (; j != NULL; j = follow(j + 12), m = m != NULL ? follow(m + 4) : NULL) {
        const u8* in;
        if ((*n)-- == 0) {
            *mat = m;
            return j;
        }
        in = nth_joint(follow(j + 8), m != NULL ? follow(m) : NULL, n, mat);
        if (in != NULL) {
            return in;
        }
    }
    return NULL;
}

static const u8* pictures_of(const u8* joint, const u8* mats, int nth, int mesh)   /* what animates that mesh's picture */
{
    const u8* mat = NULL;
    const u8* m;
    if (nth_joint(joint, mats, &nth, &mat) == NULL || mat == NULL) {
        return NULL;
    }
    for (m = follow(mat + 8); m != NULL && mesh > 0; mesh--) {
        m = follow(m);
    }
    return m != NULL ? follow(m + 8) : NULL;
}

static int half_at(const u8* p) { return p[0] << 8 | p[1]; }

static int picture_is(const u8* im, int w, int h, int format)
{
    return im != NULL && half_at(im + 4) == w && half_at(im + 6) == h && word_at(im + 8) == (u32) format && follow(im) != NULL;
}

static void grey_of(u8* to, const u8* from)   /* a palette without its colour (RGB5A3) */
{
    int i;
    for (i = 0; i < 16; i++, to += 2, from += 2) {
        const int v = half_at(from), solid = v >> 15;
        const int r = solid ? (v >> 10 & 31) * 33 / 4 : (v >> 8 & 15) * 17, g = solid ? (v >> 5 & 31) * 33 / 4 : (v >> 4 & 15) * 17;
        const int b = solid ? (v & 31) * 33 / 4 : (v & 15) * 17, y = (int) (0.3f * r + 0.59f * g + 0.11f * b);
        const int q = solid ? 0x8000 | (y >> 3) << 10 | (y >> 3) << 5 | y >> 3 : (v & 0x7000) | (y >> 4) << 8 | (y >> 4) << 4 | y >> 4;
        to[0] = (u8) (q >> 8);
        to[1] = (u8) q;
    }
}

/* The interface's stock icons, in the first costume: frame n of its picture animation is character n. */
static void icons_make(void)
{
    const DISC_PTR(DynamicModelDesc)* stock = HSD_ArchiveGetPublicAddress(&Q.icons.archive, "Stc_scemdls");
    DynamicModelDesc* icon = stock != NULL ? DP(stock[0]) : NULL;
    HSD_MatAnimJoint* mats = icon != NULL && !DISC_NULL(icon->matanims) ? DP(DP(icon->matanims)[0]) : NULL;
    const u8* t = mats != NULL ? pictures_of((const u8*) DP(icon->joint), (const u8*) mats, 1, 0) : NULL;
    HSD_TObj* reel;
    HSD_Joint* joint;
    int i, ok = t != NULL;
    if (ok) {   /* the joint's own picture, animated as the game does it */
        joint = DP(DP(icon->joint)->child);
        ok = joint != NULL && !DISC_NULL(joint->u.dobjdesc) && !DISC_NULL(DP(joint->u.dobjdesc)->mobjdesc);
    }
    if (ok) {
        reel = HSD_TObjLoadDesc((HSD_TObjDesc*) DP(DP(DP(joint->u.dobjdesc)->mobjdesc)->texdesc));
        HSD_TObjAddAnimAll(reel, (HSD_TexAnim*) t);
        for (i = 0; i < ICONS && ok; i++) {
            const HSD_Tlut* pal;
            HSD_TObjReqAnimAll(reel, (f32) i);
            HSD_TObjAnimAll(reel);
            pal = reel->tluttbl != NULL && reel->tlut_no < half_at(t + 22) ? reel->tluttbl[reel->tlut_no] : reel->tlut;
            ok = reel->imagedesc != NULL && reel->imagedesc->width == 24 && reel->imagedesc->height == 24 &&
                 reel->imagedesc->format == GX_TF_C4 && pal != NULL && pal->fmt == GX_TL_RGB5A3 && pal->n_entries == 16;
            if (ok) {
                memcpy(Q.icon[i], DP(reel->imagedesc->image_ptr), ICON_PX);
                memcpy(Q.color[i], pal->lut, 32);
                grey_of(Q.grey[i], Q.color[i]);
            }
        }
        HSD_TObjRemoveAll(reel);
    }
    if (!ok) {
        OSReport("event menu: the stock icons aren't the ones expected\n");
        Q.icons.state = FAILED;
    }
}

/* The select's CPU, HMN and N/A tags. */
static void tags_make(void)
{
    const u8* menu = HSD_ArchiveGetPublicAddress(&Q.tags.archive, "MnSelectChrDataTable");
    const u8* t = menu != NULL ? pictures_of(follow(menu + 0x40), follow(menu + 0x48), 166, 1) : NULL;
    const u8* list = t != NULL && half_at(t + 20) >= 3 ? follow(t + 12) : NULL;
    int i, ok = list != NULL;
    for (i = 0; i < 3 && ok; i++) {
        const u8* im = follow(list + 4 * i);
        ok = picture_is(im, TAG_W, TAG_H, GX_TF_IA4);
        if (ok) {
            memcpy(Q.tag[i], follow(im), TAG_W * TAG_H);
        }
    }
    if (!ok) {
        OSReport("event menu: the select's tags aren't the ones expected\n");
        Q.tags.state = FAILED;
    }
}

static void done_with(File* f)   /* copied: the file goes, what is known about it stays */
{
    const int state = f->state;
    file_free(f);
    f->state = state;
}

int me_icon(int character, int grey, f32 x0, f32 y0, f32 x1, f32 y1, f32 v)
{
    GXTlutObj lut;
    GXTexObj t;
    if (Q.icons.state != MADE || character < 0 || character >= ICONS) {
        return 0;
    }
    mk_flat(MK_PICTURES, 0.0f);
    GXInitTlutObj(&lut, grey ? Q.grey[character] : Q.color[character], GX_TL_RGB5A3, 16);
    GXLoadTlut(&lut, GX_TLUT0);
    GXInitTexObjCI(&t, Q.icon[character], 24, 24, GX_TF_C4, GX_CLAMP, GX_CLAMP, GX_FALSE, GX_TLUT0);
    GXLoadTexObj(&t, GX_TEXMAP0);
    me_tint(me_rgb(v, v, v), 1.0f);
    me_quad(x0, y0, x1, y1, 0.0f, 0.0f, 1.0f, 1.0f);
    return 1;
}

int me_tag(int which, f32 x0, f32 y0, f32 x1, f32 y1)
{
    if (Q.tags.state != MADE) {
        return 0;
    }
    mk_flat(MK_PICTURES, 0.0f);
    mk_texture(Q.tag[which], TAG_W, TAG_H, GX_TF_IA4);
    me_tint(me_white, 1.0f);
    me_quad(x0, y0, x1, y1, 0.0f, 0.0f, 1.0f, 1.0f);
    return 1;
}

/* ---- opened, every frame, shut ---- */

void me_stage_open(void)   /* what an earlier scene left went with its memory */
{
    int i;
    for (i = 0; i < R.jobs; i++) {
        R.job[i].to = NULL;   /* one still turning goes on into our buffer, for nobody */
    }
    if (Q.icons.state != MADE && Q.icons.state != FAILED) {
        memset(&Q.icons, 0, sizeof Q.icons);
    }
    if (Q.tags.state != MADE && Q.tags.state != FAILED) {
        memset(&Q.tags, 0, sizeof Q.tags);
    }
}

void me_stage_close(void)
{
    me_clip_close();
}

void me_stage_step(void)
{
    reads_through();
    want(&Q.icons, "IfAll");
    want(&Q.tags, "MnSlChr");
    if (parsed(&Q.icons)) {
        icons_make();
        done_with(&Q.icons);
    }
    if (parsed(&Q.tags)) {
        tags_make();
        done_with(&Q.tags);
    }
}

/* ---- the example ---- */

const MeClip* me_clip_of(MeShown s)   /* with Falco chosen, his own where he plays it another way */
{
    const MeEvent* e = &me_events[s.event];
    return s.who >= 0 && me_who[s.who].character == 19 && e->clip[1].name != NULL ? &e->clip[1] : &e->clip[0];
}

int me_clip_frame(MeShown s, int demo) { return (int) (demo * me_clip_of(s)->rate + 0.001f); }

int me_clip_step(MeShown s, int demo, const f32* box, f32 bright, MePlayed* out)
{
    static const u16 bit[12] = { 0x100, 0x200, 0x400, 0x800, 0x1000, 0x40, 0x20, 0x10, 8, 4, 1, 2 };   /* PAD's, by the table's twelve */
    const int f = me_clip_frame(s, demo);
    unsigned held = 0;
    int i, state;
    memset(out, 0, sizeof *out);
    state = me_clip_host(me_clip_of(s)->name, f, box, bright, &out->length, &held, out->stick, out->c);
    for (i = 0; state == 2 && i < 12; i++) {
        out->lit |= (held & bit[i]) != 0 ? 1 << i : 0;
    }
    out->lit |= (out->stick[0] != 0.0f || out->stick[1] != 0.0f ? ME_LIT_STICK : 0) | (out->c[0] != 0.0f || out->c[1] != 0.0f ? ME_LIT_C : 0);
    out->over = state == 2 && f >= out->length + me_clip_of(s)->rest;
    return state;
}
