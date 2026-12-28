/* The console recording importer (src/sourceport/game/training_ce/src/rec_console.c) against files made by
 * make_test.py: every field read back by its TM-CE name, then damaged files. This half sees TM-CE's headers. */
#include "../../../sourceport/game/training_ce/MexTK/mex.h"
#include "../../../sourceport/game/training_ce/src/events.h"
#include "../../../sourceport/game/training_ce/src/lab_common.h"
#include "../../../sourceport/game/training_ce/src/rec_data.h"
#include "../../../sourceport/game/training_ce/src/rec_console.h"

int printf(const char *, ...);
void *test_read(const char *name, unsigned *size);   /* test_game.c */
void *test_guarded(const void *data, unsigned size);
void test_free_all(void);
int test_overlay_ok(const void *overlay, int index);
int test_item_ok(const void *item, int k);
extern unsigned char test_live[2][0x3000], test_player[6][0x1000];

static int bad, checked;
#define FAIL(...) do { if (++bad <= 400) { printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define FLT(f, v) do { checked++; float g_ = (float)(f); if (g_ != (float)(v)) FAIL("%s = %f, not %f", #f, g_, (double)(v)); } while (0)
#define INT(f, v, bits) do { checked++; u64 m_ = (bits) >= 64 ? ~0ULL : (1ULL << (bits)) - 1, g_ = (u64)(f) & m_; \
    if (g_ != ((v) & m_)) FAIL("%s = %llx, not %llx", #f, g_, (u64)(v) & m_); } while (0)
/* format 2: the four bytes as they were in the file; format 1: the number */
#define ID2(f, v) do { checked++; u64 g_ = (u64)(uintptr_t)(f), w_ = __builtin_bswap32(v); if (g_ != w_) FAIL("%s = %llx, not %llx", #f, g_, w_); } while (0)
#define ID1(f, v) do { checked++; u64 g_ = (u64)(uintptr_t)(f), w_ = (u64)(s64)(int)(v); if (g_ != w_) FAIL("%s = %llx, not %llx", #f, g_, w_); } while (0)
#define FN(f, a) do { checked++; u64 g_; __builtin_memcpy(&g_, &(f), 8); if (g_ != 0x200000000ULL + (a)) FAIL("%s = %llx, not %x's function", #f, g_, a); } while (0)
#define VARF(f, k, v) do { checked++; float g_; __builtin_memcpy(&g_, (char *)&(f) + (k)*4, 4); if (g_ != (float)(v)) FAIL("%s word %d = %f, not %f", #f, k, g_, (double)(v)); } while (0)

#define LIVE(d, m) (*(typeof(((FighterData *)0)->m) *)&(d).m)

#include "checks.inc"

static int seen[RecEvent_Count], slots, quiet;

static bool on_event(void *data, u32 event) {
    seen[event]++;
    if (quiet) return false;
    switch (event) {
    case RecEvent_Savestate_v1: {
        Savestate_v1 *st = data;
        checks_v1(st);
        for (int i = 0; i < 2; ++i)
            if (!test_overlay_ok(st->ft_state[i].data[0].color, 0)) FAIL("format 1 colour overlay");
        INT(st->header.is_initialized, 1, 8);
        INT(st->ft_state[2].data[0].is_exist, 0, 32);
    } break;
    case RecEvent_Savestate_v2: {
        Savestate_v2 *st = data;
        checks_v2(st);
        INT(st->header.version_major, 2, 8);
        INT(st->item_state[2].is_exist, 0, 32);
        INT(st->item_link_state[3].is_exist, 0, 32);
        for (int k = 0; k < 2; ++k)
            if (!test_item_ok(&st->item_state[k].data, k)) FAIL("item %d's disc data", k);
        INT(st->item_state[1].var_ptrs[0].valid, 1, 1);
        ID2(*(void **)((char *)&st->item_state[1].data.item_var + st->item_state[1].var_ptrs[0].index * 8), 0x08010000U);
        INT(st->item_state[1].var_ptrs[1].valid, 0, 1);
        FighterData *fp = (FighterData *)test_live[0];
        if (((LabData *)st->event_data)->eventInfo != (void *)0x1234) FAIL("the Lab's own pointer was lost");
    } break;
    case RecEvent_RecordingSlot_v1: {
        RecEventData_RecordingSlot_v1 *d = data;
        INT(d->rec_input_data.start_frame, 10 + slots, 32);
        INT(d->rec_input_data.num, 500 + slots, 32);
        INT(d->rec_input_data.inputs[5].stickY, -5, 8);
        slots++;
    } break;
    case RecEvent_RecordingSlot_v2: {
        RecEventData_RecordingSlot_v2 *d = data;
        int ply = slots / 3, idx = slots % 3;
        INT(d->ply, ply, 8); INT(d->slot_idx, idx, 8); INT(d->input_count, 1800, 16); INT(d->start_frame, 60 + idx, 32);
        for (int k = 0; k < 3600; ++k) {
            u8 b = 0x41 + k + ply * 3;
            RecInputs *in = &d->inputs[k];
            u8 got = in->btn_dpadup << 7 | in->btn_a << 6 | in->btn_b << 5 | in->btn_x << 4 | in->btn_y << 3 | in->btn_L << 2 | in->btn_R << 1 | in->btn_Z;
            INT(got, b, 8); INT(in->stickX, k % 80, 8); INT(in->stickY, -(k % 70), 8); INT(in->substickY, -idx, 8); INT(in->trigger, k * 3 + ply, 8);
        }
        slots++;
    } break;
    case RecEvent_RNGSeedRecording: {
        RecEventData_RNGSeedRecording *d = data;
        INT(d->count, 3000, 16); INT(d->start_frame, 55, 32); INT(d->seeds[3599], 0x10203040 + 3599, 32);
    } break;
    case RecEvent_MenuSettings_Record_v1: {
        RecEventData_MenuSettings_Record_v1 *d = data;
        INT(d->hmn_mode, 1, 8); INT(d->cpu_slot, 4, 8); INT(d->loop_inputs, 1, 8); INT(d->auto_restore, 0, 8);
    } break;
    case RecEvent_MenuSettings_BehaviorOptions: {
        RecEventData_MenuSettings_BehaviorOptions *d = data;
        INT(d->counter_delay, 12, 8); INT(d->counter_advanced[9].counter_delay_shield, 82, 8);
    } break;
    case RecEvent_MenuSettings_DIOptions: {
        RecEventData_MenuSettings_DIOptions *d = data;
        INT(d->custom_tdi_count, 2, 8);
        for (int i = 0; i < 10; ++i) {
            FLT(d->custom_tdi[i].lstickX, i + .25); FLT(d->custom_tdi[i].lstickY, -i - .5); FLT(d->custom_tdi[i].cstickY, -.75);
            INT(d->custom_tdi[i].reversing, i & 1, 1); INT(d->custom_tdi[i].direction, i >> 1 & 1, 1);
        }
    } break;
    case RecEvent_MenuSettings_ActionLog: {
        RecEventData_MenuSettings_ActionLog *d = data;
        for (int i = 0; i < 10; ++i) {
            INT(d->actions[i].behavior, i, 8); INT(d->actions[i].min_lstick_x, -5 - i, 8); INT(d->actions[i].min_state_frame, 300 + i, 16);
            INT(d->actions[i].state, 1000 + i, 16); INT(d->actions[i].fastfall, !(i & 1), 1); INT(d->actions[i].iasa, i & 1, 1);
        }
    } break;
    case RecEvent_MenuSettings_CustomOSDs: {
        RecEventData_MenuSettings_CustomOSDs *d = data;
        INT(d->states[1], 300, 16); INT(d->states[3], -1, 16);
    } break;
    }
    return false;
}

/* lab.c's own copy is a function of that module; the same source, taken by make_test.py */
#include "labdata.inc"

/* A format 2 export of a stream, packed as literals only. */
static u8 *repack(const u8 *head, u32 count, const u8 *stream, u32 size, u32 *out_size) {
    u32 at = CV2_HEADER + count * 8, total = at + 5 + size * 3;
    static u8 buf[0x400000];
    memcpy(buf, head, at);
    buf[at] = size >> 24; buf[at + 1] = size >> 16; buf[at + 2] = size >> 8; buf[at + 3] = size; buf[at + 4] = 8;
    for (u32 i = 0; i < size; ++i) { u8 *p = buf + at + 5 + i * 3; p[0] = p[1] = 0; p[2] = stream[i]; }
    *out_size = total;
    return buf;
}

static EventVars test_vars;
void *mu_tmce_event_vars;
signed char mu_tmce_onload_fileno, mu_tmce_onload_slot;
void test_set_event(void *gobj) { test_vars.event_gobj = gobj; event_vars = &test_vars; }

int test_main(void) {
    unsigned size1, size2;
    u8 *v1 = test_read("v1.recdata", &size1), *v2 = test_read("v2.recdata", &size2);

    if (!RecConsole_Apply(test_guarded(v1, size1), size1, on_event)) FAIL("format 1 was refused");
    INT(seen[RecEvent_Savestate_v1], 1, 32); INT(slots, 12, 32); INT(seen[RecEvent_MenuSettings_Record_v1], 1, 32);
    test_free_all();
    slots = 0;
    if (!RecConsole_Apply(test_guarded(v2, size2), size2, on_event)) FAIL("format 2 was refused");
    INT(seen[RecEvent_Savestate_v2], 1, 32); INT(slots, 6, 32); INT(seen[RecEvent_MenuSettings_CustomOSDs], 1, 32);
    test_free_all();

    ExportMetadata m;
    memcpy(&m, v2, sizeof(m));
    RecConsole_FixMetadata(&m);
    INT(m.version, 2, 16); INT(m.image_width, 96, 16); INT(m.enable_hazards, 1, 1); INT(m.hmn, 2, 8); INT(m.cpu_costume, 3, 8);
    INT(m.stage_external, 31, 16); INT(m.stage_internal, 36, 16); INT(m.year, 2024, 16); INT(m.filename[4], '1', 8);
    ExportMetadata again = m;
    RecConsole_FixMetadata(&again); /* a native one is left alone */
    INT(__builtin_memcmp(&again, &m, sizeof(m)), 0, 32);
    printf("%d values checked, %d wrong\n", checked, bad);

    /* Damaged files: cut short, bytes changed in the file, then bytes changed in the packed events. A read or write
     * past a buffer stops the program: each buffer ends at a page that can't be touched. */
    quiet = 1;
    u32 r = 12345;
#define RND() (r = r * 1103515245u + 12345u, r >> 8)
    for (int i = 0; i < 150; ++i) {
        const u8 *from = i & 1 ? v1 : v2;
        u32 size = i & 1 ? size1 : size2, cut = i < 60 ? RND() % (i < 30 ? 200 : size) : size;
        u8 *f = test_guarded(from, cut);
        if (i >= 60)
            for (int k = 0; k < 1 + i % 5; ++k) f[RND() % (i & 2 ? 400 : size)] = RND();
        RecConsole_Apply(f, cut, on_event);
        test_free_all();
    }
    ExportData_v2 *none = 0; (void)none;
    static u8 stream[0x200000];
    u32 count = RecConsole_U32(v2 + CM_SIZE), stream_size = RecConsole_U32(v2 + CM_SIZE + 4);
    /* unpack it as the console does */
    { const u8 *in = v2 + CV2_HEADER + count * 8 + 5; u32 pos = 0;
      while (pos < stream_size) { u32 p = RecConsole_U16(in), back = p >> 8, len = back ? (p & 255) + 1 : 0;
          for (; len; --len, ++pos) stream[pos] = stream[pos - back];
          stream[pos++] = in[2]; in += 3; } }
    static u8 changed[0x200000];
    for (int i = 0; i < 40; ++i) {
        memcpy(changed, stream, stream_size);
        for (int k = 0; k < 400; ++k) changed[RND() % (CR1_MATCHINIT_SIZE + C2_SIZE)] = RND();
        u32 size; u8 *f = repack(v2, count, changed, stream_size, &size);
        RecConsole_Apply(test_guarded(f, size), size, on_event);
        test_free_all();
    }
    printf("damaged files: 190 read without a stray access\n");
    return bad != 0;
}
