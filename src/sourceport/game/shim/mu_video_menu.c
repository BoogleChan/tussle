/* Options > Screen Display as Video, with the port's video and CRT settings (docs/video-menu-mockup-2026-12-23.md).
 *
 * Melee's own screen (mn/mndeflicker.c) keeps its place, its GObj and its models; what it shows is ours: a list of five
 * sections on Melee's plates, the sections, and a test over the whole screen, all inside the one menu. The gold is the
 * material on the edges of its cube, the sample picture its own, the movements those of the game's menus. Here is what the
 * buttons do and how a change is tried; mu_video_pages.c draws. Without the host's settings, or with a disc whose pictures
 * aren't the ones expected, the screen is the game's alone. SPDX-License-Identifier: GPL-2.0-or-later */
#include <math.h>
#include <string.h>
#include <dolphin/os.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/mn/inlines.h>
#include <melee/mn/mnmain.h>
#include <melee/mn/types.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/sislib.h>
#include <mu_native.h>
#include "mu_menu_kit.h"
#include "mu_video.h"

VmMenu V;

/* All of it belongs to a menu; a match never touches it. */
MU_EXCLUSIONS(video_menu, MU_EXCLUDE(V))

enum { MENU_VIDEO = 0x15, MENU_OPTIONS = 4, DARK_FOR = 40, SWITCH_AT = 4, KEEP_MS = 15000 };

static const u8 load_ms[6] = { 0, 2, 4, 6, 8, 12 };

static int live_setting(int row)   /* these change while the picture runs; the others start it again, and are asked about */
{
    return row == MU_VIDEO_FLIP || row == MU_VIDEO_REFLEX || (row >= MU_VIDEO_TOP && row <= MU_VIDEO_ROOM);
}

static int sizes_known(void) { return V.sizes > 0; }
static int count_of(int row) { return row == MU_VIDEO_WINDOW ? V.sizes : vm_row[row].n; }   /* 0: a number */

static void get_all(void)   /* every value as the program has it */
{
    int io[24];
    int i;
    V.sizes = mu_video_host(MU_VIDEO_OP_SIZES, 0, 0, io);
    V.sizes = V.sizes > 12 ? 12 : V.sizes;
    for (i = 0; i < 2 * V.sizes; i++) {
        V.size[i / 2][i % 2] = io[i];
    }
    for (i = 0; i < MU_VIDEO_SETTINGS; i++) {
        VmState* r = &V.r[i];
        const VmRow* d = &vm_row[i];
        const int n = count_of(i);
        int v;
        if (i == MU_VIDEO_TEAR || i == MU_VIDEO_LOAD) {
            continue;
        }
        v = mu_video_host(MU_VIDEO_OP_GET, i, 0, NULL);
        if (n > 0) {
            v = v < 0 ? 0 : v >= n ? n - 1 : v;
        } else if (i != MU_VIDEO_WINDOW) {
            v = v < d->lo ? d->lo : v > d->hi ? d->hi : v;
        } else {
            v = 0;
        }
        if (v != r->v) {
            r->v = v;
            r->k = 999;
        }
    }
}

static void count_again(void) { mu_video_host(MU_VIDEO_OP_RESET, 0, 0, NULL); }

static void change(int row, int v, int way)
{
    static const f32 angle[5] = { 0.0f, -VM_PI * 0.5f, VM_PI * 0.5f, 0.0f, VM_PI };
    VmState* r = &V.r[row];
    if (v == r->v) {
        return;
    }
    if (row == MU_VIDEO_SCAN) {
        r->from = angle[r->v];
    }
    if (row == MU_VIDEO_OUTPUT) {
        V.set_was = r->v;
        V.set_at = 0;
    }
    r->f = r->e;
    r->v = v;
    r->k = 0;
    r->way = way;
    if (live_setting(row)) {
        mu_video_host(MU_VIDEO_OP_SET, row, v, NULL);
        count_again();
    } else if (row == MU_VIDEO_LOAD) {
        count_again();
    }
}

static f32 on_its_way(int row)   /* 0 to 1 */
{
    const f32 k = (f32) V.r[row].k;
    if (row == MU_VIDEO_OUTPUT) {
        return vm_clamp(k / 10.0f, 0.0f, 1.0f);
    }
    if (row == MU_VIDEO_RENDERER || row == MU_VIDEO_TVTYPE || row == MU_VIDEO_BUDGET) {
        return vm_turn(k);
    }
    return vm_row[row].n == 0 ? vm_clamp(k / 3.0f, 0.0f, 1.0f) : vm_rise(k);
}

static void apply(int row)   /* a new value that starts the picture again: it goes dark first */
{
    if (!live_setting(row) && row != MU_VIDEO_LOAD && V.r[row].v != V.from) {
        V.dark = 0;
        V.waited = 0;
        V.todo = 1;
    }
}

static void undo(void)
{
    V.keep = 0;
    V.dark = 0;
    V.waited = 0;
    V.todo = 2;
}

static int is_live(int row)
{
    return vm_row[row].sec == V.sec && vm_shown(row, V.full);
}

static int first_row(void)
{
    u8 l[MU_VIDEO_SETTINGS];
    vm_live(V.sec, V.full, l);
    return l[0];
}

static void try_step(void)   /* the dark, the change behind it, then the question */
{
    if (V.dark >= DARK_FOR) {
        return;
    }
    if (V.dark == SWITCH_AT && V.todo != 0) {
        const int undoing = V.todo == 2, row = V.row;
        V.todo = 0;
        V.keep = 0;
        if (undoing) {
            mu_video_host(MU_VIDEO_OP_UNDO, 0, 0, NULL);
        } else if (mu_video_host(MU_VIDEO_OP_TRY, row, V.r[row].v, NULL)) {
            V.keep = 1;
            V.keep_left = KEEP_MS;
        } else {
            OSReport("video menu: setting %d was refused\n", row);
        }
        get_all();
        if (!is_live(V.row)) {
            V.row = first_row();
        }
    }
    mu_video_host(MU_VIDEO_OP_STATUS, 0, 0, &V.s);
    if (V.dark == DARK_FOR - 1 && V.s.busy && V.waited++ < 1200) {   /* the picture isn't back yet */
        V.dark--;
    }
}

int mu_video_on(void)
{
    static s8 known;
    if (known == 0) {
        known = mu_video_host(MU_VIDEO_OP_STATUS, 0, 0, NULL) && mk_letters() && vm_words() ? 1 : -1;
    }
    return known > 0;
}

struct HSD_ImageDesc* mu_video_label(void) { return mu_video_on() ? vm_word_label(0) : NULL; }
struct HSD_ImageDesc* mu_video_title(void) { return mu_video_on() ? vm_word_title(0) : NULL; }

static void models_gone(void)
{
    if (V.so != NULL) {
        HSD_JObjRemoveAll(V.so);
    }
    if (V.plates != NULL) {
        HSD_JObjRemoveAll(V.plates);
    }
    if (V.cursor != NULL) {
        HSD_JObjRemoveAll(V.cursor);
    }
    V.so = V.plates = V.cursor = V.df = NULL;
    V.gobj = NULL;
}

void mu_video_open(HSD_GObj* gobj)
{
    static const char* const sound[4] = MK_MODEL("MenMainConSo_Top");
    static const char* const plates[4] = MK_MODEL("MenMainConTop_Top");
    static const char* const cursor[4] = MK_MODEL("MenMainCursor_Top");
    static int failed;
    int can, i;
    V.on = 0;
    if (failed || !mu_video_on() || !(can = mu_video_host(MU_VIDEO_OP_OPEN, 0, 0, NULL))) {
        return;
    }
    memset(&V, 0, sizeof V);
    V.can_crt = (can & MU_VIDEO_CAN_CRT) != 0;
    V.gobj = gobj;
    V.df = GET_JOBJ(gobj);
    V.so = mk_load(sound);
    V.plates = mk_load(plates);
    V.cursor = mk_load(cursor);
    if (V.so == NULL || V.plates == NULL || V.cursor == NULL || !vm_kit_open()) {
        failed = 1;
        OSReport("video menu: this disc's pictures aren't the ones expected; the screen stays the game's\n");
        models_gone();
        mu_video_host(MU_VIDEO_OP_CLOSE, 0, 0, NULL);
        return;
    }
    V.page = PAGE_LIST;
    V.out = PAGE_OPTIONS;
    V.visit = 1;
    V.no = V.tap = V.on_at = V.set_at = V.out_at = 99;
    V.dark = 999;
    for (i = 0; i < SECTIONS; i++) {
        V.since[i] = 999;
    }
    for (i = 0; i < MU_VIDEO_SETTINGS; i++) {
        V.r[i].k = 999;
    }
    get_all();
    mu_video_host(MU_VIDEO_OP_STATUS, 0, 0, &V.s);
    for (i = 0; i < MU_VIDEO_SETTINGS; i++) {
        V.r[i].e = V.r[i].f = (f32) V.r[i].v;
    }
    if (GET_MENU(gobj)->text != NULL) {   /* the game's own line for this screen */
        GET_MENU(gobj)->text->hidden = 1;
    }
    V.on = 1;
    gobj->render_cb = vm_draw;
}

static void open_page(int page, int back)
{
    int i;
    V.out = V.page;
    V.out_at = 0;
    V.page = page;
    V.at = 0;
    V.cool = 5;
    V.back = back;
    V.visit++;
    V.on_at = 99;
    V.grab = 0;
    for (i = 0; i < SECTIONS; i++) {
        V.since[i] = 999;
    }
}

static void enter(int sec)
{
    V.sec = sec;
    V.row = first_row();
    V.on_at = 0;
    V.no = 99;
    V.hide = 0;
    V.top = 0;
    memset(V.has, 0, sizeof V.has);
    count_again();
}

static void whole_screen(int on)   /* the same setting, on the menu or over the whole screen */
{
    V.full = on;
    V.at = 0;
    V.out_at = 99;
    V.visit++;
    V.hide = 0;
    V.on_at = 0;
    count_again();
    if (!is_live(V.row)) {
        V.row = V.row == MU_VIDEO_LOAD ? MU_VIDEO_TEAR : first_row();
    }
}

/* The setting the stick points at: the nearest that way, straight ahead before off to the side; past the last one, round to
 * the far side. */
static int toward(int row, int dx, int dy)
{
    u8 l[MU_VIDEO_SETTINGS];
    const int n = vm_live(V.sec, 0, l), a = dx ? 0 : 1, o = 1 - a, s = dx + dy;
    const f32* me = V.box[row];
    f32 best = 1e9f, far = 1e9f;
    int i, at = 0, to = -1, round = -1;
    for (i = 0; i < n; i++) {
        at = l[i] == row ? i : at;
    }
    if (V.sec == PICTURE) {
        return l[(at + (dx ? dx : -dy) + n) % n];
    }
    if (V.sec == SCREEN) {   /* one column, that rolls when it is long */
        return dy ? l[(at - dy + n) % n] : row;
    }
    if (!V.has[row]) {
        return l[0];
    }
    for (i = 0; i < n; i++) {
        const f32* b = V.box[l[i]];
        f32 along, off, side, past;
        if (l[i] == row || !V.has[l[i]]) {
            continue;
        }
        along = (b[2 * a] + b[2 * a + 1] - me[2 * a] - me[2 * a + 1]) * 0.5f * s;
        off = fabsf(b[2 * o] + b[2 * o + 1] - me[2 * o] - me[2 * o + 1]) * 0.5f;
        side = (b[2 * o] > me[2 * o] ? b[2 * o] : me[2 * o]) - (b[2 * o + 1] < me[2 * o + 1] ? b[2 * o + 1] : me[2 * o + 1]);
        side = side < 0.0f ? 0.0f : side;
        past = s > 0 ? b[2 * a] - me[2 * a + 1] : me[2 * a] - b[2 * a + 1];
        if (past > -0.6f) {
            if (along + side * 3.0f + off * 0.3f < best) {
                best = along + side * 3.0f + off * 0.3f;
                to = l[i];
            }
        } else if (along < -1.0f && side < 0.2f && along + off * 0.3f < far) {
            far = along + off * 0.3f;
            round = l[i];
        }
    }
    return to >= 0 ? to : round >= 0 ? round : row;
}

static void nothing_there(void)   /* a shake of the head */
{
    V.no = 0;
    lbAudioAx_80024030(3);
}

static void go_to(int row)
{
    if (row != V.row) {
        sfxMove();
        V.row = row;
        V.on_at = 0;
        V.no = 99;
    }
}

static int next_row(int dx, int dy)   /* in order, round the ends */
{
    u8 l[MU_VIDEO_SETTINGS];
    const int n = vm_live(V.sec, V.full, l);
    int i, at = 0;
    for (i = 0; i < n; i++) {
        at = l[i] == V.row ? i : at;
    }
    return l[(at + (dx ? dx : -dy) + n) % n];
}

static void held(unsigned int e, int dx, int dy)   /* the stick works the part; A leaves it there, B puts it back */
{
    const int row = V.row, n = count_of(row);
    const VmRow* d = &vm_row[row];
    int way, v, dir;
    if (e & (MenuInput_AButton | MenuInput_StartButton)) {
        sfxForward();
        V.grab = 0;
        V.tap = 0;
        apply(row);
        return;
    }
    if (e & MenuInput_Back) {
        sfxBack();
        change(row, V.from, -1);
        V.grab = 0;
        return;
    }
    if (dx == 0 && dy == 0) {
        return;
    }
    dir = dx * 2 + dy;
    V.run = V.t - V.ran <= 6 && V.run_dir == dir ? V.run + 1 : 0;
    V.run_dir = dir;
    V.ran = V.t;
    way = dx ? dx : dy * d->up;
    if (n == 0 && row != MU_VIDEO_WINDOW) {
        v = V.r[row].v + d->step * way * (V.run > 8 ? 3 : 1);
        v = v < d->lo ? d->lo : v > d->hi ? d->hi : v;
    } else {
        v = V.r[row].v + way;
        if (row == MU_VIDEO_OUTPUT && !V.can_crt && v > 0) {   /* this program has no CRT output */
            v = 0;
        }
        v = v < 0 ? 0 : v >= n ? n - 1 : v;
    }
    if (v == V.r[row].v) {
        if (V.run == 0) {
            nothing_there();
        }
        return;
    }
    sfxMove();
    change(row, v, way);
}

static void take(void)   /* A on a setting */
{
    const int row = V.row, n = count_of(row);
    if (vm_locked(row) || (row == MU_VIDEO_WINDOW && !sizes_known()) || (row == MU_VIDEO_OUTPUT && !V.can_crt)) {
        nothing_there();
        return;
    }
    if (row == MU_VIDEO_TEAR) {
        sfxForward();
        whole_screen(1);
        return;
    }
    V.from = V.r[row].v;
    if (row == MU_VIDEO_MISTER && V.from == 0) {   /* the search answers in mu_video_frame */
        if (!V.looking && mu_video_host(MU_VIDEO_OP_MISTER, 0, 0, NULL)) {
            sfxForward();
            V.looking = 1;
        }
        return;
    }
    if (n == 2) {
        sfxForward();
        change(row, 1 - V.from, V.from ? -1 : 1);
        apply(row);
        return;
    }
    sfxForward();
    V.grab = 1;
    V.tap = 0;
    V.r[row].way = 0;
}

int mu_video_input(unsigned int e)
{
    const int dx = e & MenuInput_Left ? -1 : e & MenuInput_Right ? 1 : 0;
    const int dy = dx ? 0 : e & MenuInput_Up ? 1 : e & MenuInput_Down ? -1 : 0;
    const int yes = (e & (MenuInput_AButton | MenuInput_StartButton)) != 0;
    if (!V.on) {
        return 0;
    }
    if (V.cool > 0) {
        return 1;
    }
    if (V.page == PAGE_LIST) {
        if (e & MenuInput_Back) {   /* the game's own way back, and its sound */
            open_page(PAGE_OPTIONS, 0);
            V.panel_left = 50;
            mu_video_host(MU_VIDEO_OP_CLOSE, 0, 0, NULL);
            return 2;
        }
        if (V.at < 20) {
            return 1;
        }
        if (dy) {
            sfxMove();
            V.since[V.sec] = 0;
            V.sec = (V.sec + (dy > 0 ? SECTIONS - 1 : 1)) % SECTIONS;
            V.since[V.sec] = 0;
        } else if (yes) {
            sfxForward();
            V.full = 0;
            enter(V.sec);
            open_page(V.sec, 0);
        }
        return 1;
    }
    if (V.at < 16 || V.dark < DARK_FOR) {
        return 1;
    }
    if (V.keep) {
        if (yes) {
            sfxForward();
            V.keep = 0;
            mu_video_host(MU_VIDEO_OP_KEEP, 0, 0, NULL);
        } else if (e & MenuInput_Back) {
            sfxBack();
            undo();
        }
        return 1;
    }
    if (V.about) {
        if (e & (MenuInput_Back | MenuInput_XButton)) {
            sfxBack();
            V.about = 0;
        } else if (dx || dy) {
            go_to(next_row(dx, dy));
        }
        return 1;
    }
    if ((e & MenuInput_StartButton) && V.full) {
        V.hide = !V.hide;
        return 1;
    }
    if (V.looking) {   /* until the search has an answer */
        return 1;
    }
    if (V.grab) {
        held(e, dx, dy);
        return 1;
    }
    if (e & MenuInput_Back) {
        sfxBack();
        if (V.hide) {
            V.hide = 0;
        } else if (V.full) {
            whole_screen(0);
        } else {
            open_page(PAGE_LIST, 1);
        }
    } else if (e & MenuInput_XButton) {
        sfxForward();
        V.about = 1;
        V.hide = 0;
    } else if (e & MenuInput_YButton) {
        sfxForward();
        whole_screen(!V.full);
    } else if (e & (MenuInput_LTrigger | MenuInput_RTrigger)) {
        if (V.full) {
            sfxMove();
            enter((V.sec + (e & MenuInput_RTrigger ? 1 : SECTIONS - 1)) % SECTIONS);
            V.page = V.sec;
        }
    } else if (dx || dy) {
        V.hide = 0;
        go_to(V.full ? next_row(dx, dy) : toward(V.row, dx, dy));
    } else if (yes) {
        take();
    }
    return 1;
}

int mu_video_frame(void)
{
    int i;
    if (!V.on) {
        return 0;
    }
    V.t++;
    V.at++;
    V.out_at++;
    V.dark++;
    V.set_at++;
    V.no++;
    V.tap++;
    V.on_at++;
    V.cool -= V.cool > 0;
    for (i = 0; i < SECTIONS; i++) {
        V.since[i]++;
    }
    if (!(V.full && V.sec == SYNC) && V.r[MU_VIDEO_LOAD].v != 0) {   /* a test's own: off as soon as it is left */
        V.r[MU_VIDEO_LOAD].v = 0;
        V.r[MU_VIDEO_LOAD].k = 999;
    }
    try_step();
    if (V.dark >= DARK_FOR) {
        mu_video_host(MU_VIDEO_OP_STATUS, 0, 0, &V.s);
        if (V.keep) {
            V.keep_left = V.s.left_ms;
            if (V.keep_left <= 0) {
                undo();
            }
        }
        if (V.looking && !V.s.searching) {
            V.looking = 0;
            if (V.s.found > 0 && V.row == MU_VIDEO_MISTER) {
                change(MU_VIDEO_MISTER, 1, 1);
                apply(MU_VIDEO_MISTER);
            }
        }
        if (V.full && V.sec == SYNC && V.r[MU_VIDEO_LOAD].v != 0 && V.t % 60 == 0) {
            mu_video_host(MU_VIDEO_OP_LOAD, load_ms[V.r[MU_VIDEO_LOAD].v], 0, NULL);
        }
    }
    for (i = 0; i < MU_VIDEO_SETTINGS; i++) {
        VmState* r = &V.r[i];
        const f32 k = (r->k++, on_its_way(i));
        r->e = k >= 1.0f ? (f32) r->v : vm_mix(r->f, (f32) r->v, k);
    }
    return 1;
}

int mu_video_closing(void)
{
    if (!V.on) {
        return 0;
    }
    V.t++;
    if (++V.out_at < 20) {
        return 1;
    }
    V.on = 0;
    vm_kit_close();
    models_gone();
    return 2;
}

void mu_video_panel(HSD_JObj* panel)
{
    if (V.on && mn_804A04F0.cur_menu == MENU_VIDEO) {
        vm_panel(panel);
    } else if (V.panel_left > 0) {   /* the window shut and opened again as Options comes back */
        if (mn_804A04F0.cur_menu == MENU_OPTIONS && --V.panel_left > 0) {
            V.at = 50 - V.panel_left;
            vm_panel(panel);
        } else {
            V.panel_left = 0;
            vm_panel_back(panel);
        }
    }
}
