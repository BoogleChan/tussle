/* Native build: imports recordings exported by Training Mode CE on a console or in Dolphin.
 *
 * An export is TM-CE's own structs as they are in memory: on the console big-endian, with 4-byte pointers. Here they
 * become this build's, one event at a time, and then go through the same ExportData_ApplyEvent as a native export.
 * A savestate's game structs are converted by shim/mu_tmce_console.c; rec_console_layout.h has the console's offsets.
 *
 * A file can come from anyone, so nothing in it is trusted: every size, index and object id is checked. */
#include "../MexTK/mex.h"
#include "events.h"
#include "rec_data.h"
#include "rec_console.h"
#include "rec_console_layout.h"
#include "../include/mu_tmce_console.h"

#define MAX_EVENTS 256
#define MAX_STREAM 0x200000
#define MAX_BONES 140

static float F32(const u8 *p) {
    u32 word = RecConsole_U32(p);
    float f;
    memcpy(&f, &word, sizeof(f));
    return f;
}

static void Floats(void *dst, const u8 *src, u32 count) {
    float *f = dst;
    for (u32 i = 0; i < count; ++i) f[i] = F32(src + i*4);
}

// LZ77 ############################################################

// lz77Decompress for the console's byte order. Returns the size, or 0 if the data does not add up.
static u32 Decompress(const u8 *in, u32 in_size, u8 *out, u32 out_size) {
    if (in_size < 5 || RecConsole_U32(in) > out_size) return 0;
    u32 size = RecConsole_U32(in);
    u32 width = in[4];
    if (width == 0 || width > 15) return 0;

    u32 read = 5, pos = 0;
    while (pos < size) {
        if (read + 3 > in_size) return 0;
        u32 pointer = RecConsole_U16(in + read);
        u32 back = pointer >> width;
        u32 length = back ? (pointer & ((1u << width) - 1)) + 1 : 0;
        if (back > pos || pos + length >= size) return 0;
        for (; length > 0; --length, ++pos) out[pos] = out[pos - back];
        out[pos++] = in[read + 2];
        read += 3;
    }
    return size;
}

// INPUTS AND SETTINGS #############################################

static void Inputs(RecInputs *dst, const u8 *src, u32 count) {
    for (u32 i = 0; i < count; ++i, src += 6) {
        dst[i].btn_dpadup = src[0] >> 7;
        dst[i].btn_a = src[0] >> 6;
        dst[i].btn_b = src[0] >> 5;
        dst[i].btn_x = src[0] >> 4;
        dst[i].btn_y = src[0] >> 3;
        dst[i].btn_L = src[0] >> 2;
        dst[i].btn_R = src[0] >> 1;
        dst[i].btn_Z = src[0];
        dst[i].stickX = src[1];
        dst[i].stickY = src[2];
        dst[i].substickX = src[3];
        dst[i].substickY = src[4];
        dst[i].trigger = src[5];
    }
}

// OBJECT IDS ######################################################

// How many of each object the converted savestate can name.
static struct { int fighters, items, links; } ids;

// Format 2: an IDInfo's four bytes, in the pointer's place (savestate_v2.c IDPack). 0 when there is no such object.
static void *ObjectID(const u8 *p) {
    void *id = 0;
    int count = p[0] == MATCHPLINK_FIGHTER ? ids.fighters
              : p[0] == MATCHPLINK_ITEM ? ids.items
              : p[0] == MATCHPLINK_ITEMLINK ? ids.links
              : p[0] < 64 && p[0] != 0 ? 256 : 0; // looked up in a list that may be shorter
    if (p[1] < count) memcpy(&id, p, 4);
    return id;
}

static void *FighterID(const u8 *p) { return p[0] == MATCHPLINK_FIGHTER ? ObjectID(p) : 0; }
static void *LinkID(const u8 *p) { return p[0] == MATCHPLINK_ITEMLINK ? ObjectID(p) : 0; }

// A joint: its place in the model or in the fighter's bones.
static void *JointID(const u8 *p, u32 count) {
    void *id = 0;
    if (p[0] == 1 && p[2] < count) memcpy(&id, p, 4);
    return id;
}

// Format 1: numbers, -1 for none.
static void *FighterID_v1(const u8 *p) {
    u32 id = RecConsole_U32(p);
    bool exists = id < 0x60 && (id & 0xF) < 2 && Fighter_GetSubcharGObj(id >> 4, id & 0xF) != 0;
    return exists ? (void *)(uintptr_t)id : (void *)(intptr_t)-1;
}

static void *BoneID_v1(const u8 *p, u32 count) {
    u32 id = RecConsole_U32(p);
    return id < count ? (void *)(uintptr_t)id : (void *)(intptr_t)-1;
}

// SAVESTATES ######################################################

static void Header(SavestateHeader *dst, const u8 *src) {
    memcpy(dst, src, 4);
    dst->frame = RecConsole_U32(src + 4);
}

// The move staling queue: an index, then ten pairs of 16-bit numbers.
static void StaleMoves(int *dst, const u8 *src) {
    dst[0] = RecConsole_U32(src);
    if ((u32)dst[0] >= 10) dst[0] = 0;
    u16 *moves = (u16 *)&dst[1];
    for (int i = 0; i < 20; ++i) moves[i] = RecConsole_U16(src + 4 + i*2);
}

static u32 BoneCount(FighterData *fp) {
    return fp->bone_num > 0 && fp->bone_num < MAX_BONES ? fp->bone_num : MAX_BONES;
}

// What both formats keep of a fighter. `C` is the format's offset prefix.
//
// The loader copies most parts straight into the live fighter, so their bytes are laid out as FighterData has them,
// which is not always how the savestate's own struct of the same name does: LIVE is a part seen that way.
#define LIVE(m) (*(typeof(((FighterData *)0)->m) *)&dst->m)
#define PART_SIZE(m) (sizeof(LIVE(m)) > sizeof(dst->m) ? sizeof(LIVE(m)) : sizeof(dst->m))
#define PART(C, m) \
    mu_tmce_console_copy(MU_CON_FIGHTER, src + C##_##m, CFT_##m, C##S_##m, (u8 *)&dst->m, \
                         offsetof(FighterData, m), PART_SIZE(m), &from)
#define PART_COMMON(C) \
    dst->is_exist = 1; \
    dst->state_id = RecConsole_U32(src + 4); \
    dst->facing_direction = F32(src + 8); \
    dst->state_frame = F32(src + 12); \
    dst->state_rate = F32(src + 16); \
    dst->state_blend = F32(src + 20); \
    dst->ecb_bot_lock_frames = RecConsole_U32(src + C##_ecb_bot_lock_frames); \
    PART(C, phys); \
    PART(C, input); \
    PART(C, coll_data); \
    PART(C, color); \
    PART(C, hitbox); \
    PART(C, throw_hitbox); \
    PART(C, thrown_hitbox); \
    PART(C, flags); \
    PART(C, ftcmd_var); \
    PART(C, dmg); \
    PART(C, grab); \
    PART(C, jump); \
    PART(C, smash); \
    PART(C, hurt); \
    PART(C, shield); \
    PART(C, shield_bubble); \
    PART(C, reflect_bubble); \
    PART(C, absorb_bubble); \
    PART(C, reflect_hit); \
    PART(C, absorb_hit); \
    PART(C, cb); \
    from_camera.live = (const u8 *)fp->camera_subject; \
    mu_tmce_console_copy(MU_CON_CAMERA, src + C##_camera_subject, 0, C##S_camera_subject, \
                         (u8 *)&dst->camera_subject, 0, sizeof(dst->camera_subject), &from_camera)

_Static_assert(sizeof(((FtSaveStateData_v2 *)0)->mu_cpu_room) == sizeof(((FighterData *)0)->cpu), "room for the CPU data");

static bool Fighter_v1(FtSaveStateData_v1 *dst, const u8 *src, FighterData *fp) {
    MuTmceConsoleFrom from = { (const u8 *)fp, mu_tmce_console_fighter_joint(fp), 0 };
    MuTmceConsoleFrom from_camera = { 0 }, from_var = from, from_state = { 0, from.joint, 0 };
    int state = RecConsole_U32(src + 4);
    if (!mu_tmce_console_state_ok(fp, state)) return false;

    PART_COMMON(C1);
    from_var.live = (const u8 *)&fp->fighter_var;
    mu_tmce_console_vars(MU_CON_FIGHTER_VAR, fp->kind, state, src + C1_fighter_var, C1S_fighter_var,
                         (u8 *)&dst->fighter_var, sizeof(dst->fighter_var), &from_var, 0, 0, 0);
    mu_tmce_console_vars(MU_CON_STATE_VAR, fp->kind, state, src + C1_state_var, C1S_state_var,
                         (u8 *)&dst->state_var, sizeof(dst->state_var), &from_state, 0, 0, 0);
    mu_tmce_console_fighter_fix(fp, state, src + C1_cb, &dst->cb, 0, &dst->color);

    u32 bones = BoneCount(fp);
    #define HITBOX_v1(m, k) do { \
        const u8 *hit = src + C1_##m + (k)*CH_SIZE; \
        ftHit *d = (ftHit *)&dst->m + (k); \
        d->bone = BoneID_v1(hit + CH_BONE, bones); \
        for (u32 v = 0; v < countof(d->victims); ++v) \
            d->victims[v].data = FighterID_v1(hit + CH_VICTIM_DATA + v*CH_VICTIM_SIZE); \
    } while (0)
    for (int k = 0; k < 4; ++k) HITBOX_v1(hitbox, k);
    for (int k = 0; k < 2; ++k) HITBOX_v1(throw_hitbox, k);
    HITBOX_v1(thrown_hitbox, 0);

    LIVE(dmg).hit_log.source = FighterID_v1(src + C1_dmg + CFD_SOURCE);
    LIVE(grab).attacker = FighterID_v1(src + C1_grab + CFG_attacker);
    LIVE(grab).victim = FighterID_v1(src + C1_grab + CFG_victim);
    if (LIVE(grab).attacker == (void *)(intptr_t)-1) LIVE(flags).is_robj_child = 0; // held by nobody
    if (from.unresolved) OSReport("console recording: %i callbacks are not in this build\n", from.unresolved);
    return true;
}

static bool Fighter_v2(FtSaveStateData_v2 *dst, const u8 *src, FighterData *fp) {
    MuTmceConsoleFrom from = { (const u8 *)fp, mu_tmce_console_fighter_joint(fp), 0 };
    MuTmceConsoleFrom from_camera = { 0 }, from_var = from, from_state = { 0, from.joint, 0 };
    int state = RecConsole_U32(src + 4);
    if (!mu_tmce_console_state_ok(fp, state)) return false;

    PART_COMMON(C2);
    dst->ledge_cooldown = RecConsole_U32(src + C2_ledge_cooldown);
    dst->jab2_timer = F32(src + C2_jab2_timer);
    PART(C2, cpu);
    PART(C2, wall);
    from_var.live = (const u8 *)&fp->fighter_var;
    mu_tmce_console_vars(MU_CON_FIGHTER_VAR, fp->kind, state, src + C2_fighter_var, C2S_fighter_var,
                         (u8 *)&dst->fighter_var, sizeof(dst->fighter_var), &from_var,
                         src + C2_fighter_var_ptrs, (u8 *)dst->fighter_var_ptrs, sizeof(dst->fighter_var_ptrs));
    mu_tmce_console_vars(MU_CON_STATE_VAR, fp->kind, state, src + C2_state_var, C2S_state_var,
                         (u8 *)&dst->state_var, sizeof(dst->state_var), &from_state,
                         src + C2_state_var_ptrs, (u8 *)dst->state_var_ptrs, sizeof(dst->state_var_ptrs));
    mu_tmce_console_fighter_fix(fp, state, src + C2_cb, &dst->cb, &dst->cpu, &dst->color);

    u32 bones = BoneCount(fp);
    #define HITBOX_v2(m, k) do { \
        const u8 *hit = src + C2_##m + (k)*CH_SIZE; \
        ftHit *d = (ftHit *)&dst->m + (k); \
        d->bone = JointID(hit + CH_BONE, bones); \
        for (u32 v = 0; v < countof(d->victims); ++v) \
            d->victims[v].data = FighterID(hit + CH_VICTIM_DATA + v*CH_VICTIM_SIZE); \
    } while (0)
    for (int k = 0; k < 4; ++k) HITBOX_v2(hitbox, k);
    for (int k = 0; k < 2; ++k) HITBOX_v2(throw_hitbox, k);
    HITBOX_v2(thrown_hitbox, 0);

    dst->item.x1970 = RecConsole_U32(src + C2_item); // field by field, unlike the rest
    dst->item.held = ObjectID(src + C2_item + CFI_held);
    dst->item.held_2 = ObjectID(src + C2_item + CFI_held_2);
    dst->item.held_3 = ObjectID(src + C2_item + CFI_held_3);
    dst->item.head = ObjectID(src + C2_item + CFI_head);
    dst->item.held_special = ObjectID(src + C2_item + CFI_held_special);
    LIVE(dmg).hit_log.source = ObjectID(src + C2_dmg + CFD_SOURCE);
    LIVE(grab).attacker = FighterID(src + C2_grab + CFG_attacker);
    LIVE(grab).victim = FighterID(src + C2_grab + CFG_victim);
    if (LIVE(grab).attacker == 0) LIVE(flags).is_robj_child = 0; // held by nobody
    if (from.unresolved) OSReport("console recording: %i callbacks are not in this build\n", from.unresolved);
    return true;
}

static bool GObjState(GOBJSaveState_v2 *dst, const u8 *src, int entity_class, int p_link) {
    dst->entity_class = RecConsole_U16(src + CG_entity_class);
    memcpy(&dst->p_link, src + CG_p_link, 6); // p_link, gx_link, p_priority, gx_pri, obj_kind, data_kind
    if (dst->entity_class != entity_class || dst->p_link != p_link || (u8)dst->gx_link >= 64) return false;
    dst->gx_cb = mu_tmce_console_function(RecConsole_U32(src + CG_gx_cb));
    dst->cobj_links = ((u64)RecConsole_U32(src + CG_cobj_links) << 32) | RecConsole_U32(src + CG_cobj_links + 4);
    dst->destructor_function = mu_tmce_console_function(RecConsole_U32(src + CG_destructor_function));
    if (dst->gx_cb == 0 || dst->destructor_function == 0) return false;

    for (u32 i = 0; i < countof(dst->proc); ++i) {
        u32 address = RecConsole_U32(src + CG_proc + i*4);
        if (address == 0) break;
        dst->proc[i] = mu_tmce_console_function(address);
        dst->proc_s_link[i] = src[CG_proc_s_link + i];
        if (dst->proc[i] == 0 || (u8)dst->proc_s_link[i] > *stc_gobj_proc_num) return false;
        // HSD_GObjProc's flags: two single bits, then two pairs, from the byte's other end
        u8 flags = src[CG_proc_flags + i];
        dst->proc_flags[i] = (flags >> 7) | ((flags >> 6 & 1) << 1) | ((flags >> 4 & 3) << 2) | ((flags >> 2 & 3) << 4);
    }
    return true;
}

static bool Item_v2(ItemSaveState_v2 *dst, const u8 *src, void *joint) {
    const u8 *item = src + CI_data;
    MuTmceConsoleFrom from = { 0, joint, 0 };
    ItemData *d = &dst->data;

    dst->is_exist = 1;
    if (!GObjState(&dst->gobj, src + CI_gobj, HSD_GOBJ_CLASS_ITEM, MATCHPLINK_ITEM)) return false;
    Floats(&dst->jobj, src + CI_jobj, CJ_SIZE / 4);

    mu_tmce_console_copy(MU_CON_ITEM, item, 0, CI_DATA_SIZE, (u8 *)d, 0, sizeof(*d), &from);
    mu_tmce_console_vars(MU_CON_ITEM_VAR, mu_tmce_console_item_kind(item), 0, item + CID_VAR, CID_VAR_SIZE,
                         (u8 *)&d->item_var, sizeof(d->item_var), &from,
                         src + CI_var_ptrs, (u8 *)dst->var_ptrs, sizeof(dst->var_ptrs));
    if (!mu_tmce_console_item_fix(d, item)) return false;

    d->item = ObjectID(item + CID_ITEM);
    d->dmg.xc90 = ObjectID(item + CID_XC90);
    d->dmg.source_fighter = ObjectID(item + CID_SOURCE_FIGHTER);
    d->dmg.source_item = ObjectID(item + CID_SOURCE_ITEM);
    d->dmg.reflect = ObjectID(item + CID_REFLECT);
    d->hit_fighter = ObjectID(item + CID_HIT_FIGHTER);
    d->detected_fighter = ObjectID(item + CID_DETECTED);
    d->unk_fighter = ObjectID(item + CID_UNK);
    d->grabbed_fighter = ObjectID(item + CID_GRABBED);
    d->attacker_item = ObjectID(item + CID_ATTACKER);
    d->fighter_gobj = FighterID(item + CID_FIGHTER);
    d->coll_data.gobj = ObjectID(item + CID_COLL);
    for (int i = 0; i < 4; ++i) d->hitbox[i].bone = JointID(item + CID_HIT_BONE + i*CID_HIT_SIZE, 256);
    for (int i = 0; i < 2; ++i) d->it_hurt[i].jobj = JointID(item + CID_HURT_BONE + i*CID_HURT_SIZE, 256);

    if (d->fighter_gobj) {
        dst->attached = JointID(src + CI_attached, 256);
        dst->attached_to = JointID(src + CI_attached_to, 256);
    }
    if (from.unresolved) OSReport("console recording: %i item callbacks are not in this build\n", from.unresolved);
    return from.unresolved == 0;
}

static bool ItemLink_v2(ItemLinkSaveState_v2 *dst, const u8 *src, void *joint) {
    const u8 *link = src + CL_data;
    MuTmceConsoleFrom from = { 0, joint, 0 };
    ItemLinkData *d = &dst->data;

    dst->is_exist = 1;
    if (!GObjState(&dst->gobj, src + CL_gobj, HSD_GOBJ_CLASS_ITEMLINK, MATCHPLINK_ITEMLINK)) return false;
    Floats(&dst->jobj, src + CL_jobj, CJ_SIZE / 4);

    // its model is found through the item it hangs from
    dst->parent_item = src[CL_parent_item] == MATCHPLINK_ITEM ? ObjectID(src + CL_parent_item) : 0;
    dst->parent_item_attributes_jobj_desc_idx = RecConsole_U32(src + CL_parent_item_attributes_jobj_desc_idx);
    if (dst->parent_item == 0 || (u32)dst->parent_item_attributes_jobj_desc_idx >= 40) return false;

    mu_tmce_console_copy(MU_CON_ITEMLINK, link, 0, CL_DATA_SIZE, (u8 *)d, 0, sizeof(*d), &from);
    d->prev = LinkID(link + CLD_prev);
    d->next = LinkID(link + CLD_next);
    d->coll_data.gobj = ObjectID(link + CLD_coll_data_gobj);
    d->x1D0_GObj = ObjectID(link + CLD_x1D0_GObj);
    dst->parent_fighter = FighterID(src + CL_parent_fighter);
    d->x1D4_JObj = dst->parent_fighter ? JointID(link + CLD_x1D4_JObj, 256) : 0;
    return true;
}

static int CountExisting(const u8 *src, u32 size, int max) {
    int count = 0;
    while (count < max && RecConsole_U32(src + count*size) != 0) count++;
    return count;
}

static bool Savestate_v1_FromConsole(Savestate_v1 *dst, const u8 *src) {
    Header(&dst->header, src);
    RecConsole_LabData(dst->event_data, src + C1_EVENT);
    for (int i = 0; i < 6; ++i) {
        const u8 *player = src + C1_FT_STATE + i*C1_PLY_SIZE;
        FtSaveState_v1 *d = &dst->ft_state[i];
        MuTmceConsoleFrom from = { (const u8 *)Fighter_GetPlayerblock(i), 0, 0 };
        mu_tmce_console_copy(MU_CON_PLAYER, player + C1_PLAYER, 0, C1_PLAYER_SIZE,
                             (u8 *)&d->player_block, 0, sizeof(d->player_block), &from);
        StaleMoves(d->stale_queue, player + C1_STALE);
        for (int j = 0; j < 2; ++j) {
            GOBJ *fighter = Fighter_GetSubcharGObj(i, j);
            const u8 *data = player + j*C1_FT_SIZE;
            if (RecConsole_U32(data) == 0 || fighter == 0) continue;
            if (!Fighter_v1(&d->data[j], data, fighter->userdata)) return false;
        }
    }
    return true;
}

static bool Savestate_v2_FromConsole(Savestate_v2 *dst, const u8 *src) {
    Header(&dst->header, src);
    RecConsole_LabData(dst->event_data, src + C2_EVENT);

    void *joint = 0;
    ids.fighters = 0;
    for (GOBJ *gobj = (*stc_gobj_lookup)[MATCHPLINK_FIGHTER]; gobj; gobj = gobj->next) {
        if (joint == 0) joint = mu_tmce_console_fighter_joint(gobj->userdata);
        ids.fighters++;
    }

    // Items name each other by their places in the list, so they all come over or none do.
    ids.items = CountExisting(src + C2_ITEMS, CI_SIZE, countof(dst->item_state));
    ids.links = CountExisting(src + C2_LINKS, CL_SIZE, countof(dst->item_link_state));
    bool ok = true;
    for (int i = 0; ok && i < ids.items; ++i)
        ok = Item_v2(&dst->item_state[i], src + C2_ITEMS + i*CI_SIZE, joint);
    for (int i = 0; ok && i < ids.links; ++i)
        ok = ItemLink_v2(&dst->item_link_state[i], src + C2_LINKS + i*CL_SIZE, joint);
    if (!ok) {
        OSReport("console recording: its %i items can't be made here; left out\n", ids.items);
        memset(dst->item_state, 0, sizeof(dst->item_state));
        memset(dst->item_link_state, 0, sizeof(dst->item_link_state));
        ids.items = ids.links = 0;
    }

    for (int i = 0; i < 6; ++i) {
        const u8 *player = src + C2_FT_STATE + i*C2_PLY_SIZE;
        FtSaveState_v2 *d = &dst->ft_state[i];
        MuTmceConsoleFrom from = { (const u8 *)Fighter_GetPlayerblock(i), 0, 0 };
        mu_tmce_console_copy(MU_CON_PLAYER, player + C2_PLAYER, 0, C2_PLAYER_SIZE,
                             (u8 *)&d->playerblock, 0, sizeof(d->playerblock), &from);
        StaleMoves(d->stale_queue, player + C2_STALE);
        for (int j = 0; j < 2; ++j) {
            GOBJ *fighter = Fighter_GetSubcharGObj(i, j);
            const u8 *data = player + j*C2_FT_SIZE;
            if (RecConsole_U32(data) == 0 || fighter == 0) continue;
            if (!Fighter_v2(&d->data[j], data, fighter->userdata)) return false;
        }
    }
    Floats(&dst->stage_state, src + C2_STAGE, 4); // three floats and a timer, all 4 bytes
    return true;
}

// EVENTS ##########################################################

// What an event takes on the console; the rest, all bytes, take what they do here.
static u32 ConsoleSize(u32 event) {
    switch (event) {
        case RecEvent_MatchInit: return CR1_MATCHINIT_SIZE;
        case RecEvent_Savestate_v1: return C1_SIZE;
        case RecEvent_Savestate_v2: return C2_SIZE;
        default: return rec_event_data_sizes[event];
    }
}

// Makes one event native in `dst`, which is zeroed. `src` has ConsoleSize(event) bytes.
static bool Event(void *dst, const u8 *src, u32 event) {
    switch (event) {
        case RecEvent_MatchInit: return false; // saved, never applied
        case RecEvent_Savestate_v1: return Savestate_v1_FromConsole(dst, src);
        case RecEvent_Savestate_v2: return Savestate_v2_FromConsole(dst, src);

        case RecEvent_RecordingSlot_v1: {
            RecInputData_v1 *d = dst;
            d->start_frame = RecConsole_U32(src);
            u32 num = RecConsole_U32(src + 4);
            d->num = num <= REC_LENGTH ? num : 0;
            Inputs(d->inputs, src + 8, REC_LENGTH);
        } break;

        case RecEvent_RecordingSlot_v2: {
            RecEventData_RecordingSlot_v2 *d = dst;
            d->ply = src[0];
            d->slot_idx = src[1];
            d->input_count = RecConsole_U16(src + 2);
            d->start_frame = RecConsole_U32(src + 4);
            Inputs(d->inputs, src + 8, REC_LENGTH);
        } break;

        case RecEvent_RNGSeedRecording: {
            RecEventData_RNGSeedRecording *d = dst;
            d->count = RecConsole_U16(src);
            d->start_frame = RecConsole_U32(src + 4);
            for (int i = 0; i < REC_LENGTH; ++i) d->seeds[i] = RecConsole_U32(src + 8 + i*4);
        } break;

        case RecEvent_MenuSettings_DIOptions: {
            RecEventData_MenuSettings_DIOptions *d = dst;
            memcpy(d, src, 5);
            if (d->custom_tdi_count > countof(d->custom_tdi)) d->custom_tdi_count = countof(d->custom_tdi);
            for (u32 i = 0; i < countof(d->custom_tdi); ++i) {
                const u8 *tdi = src + 8 + i*20;
                Floats(&d->custom_tdi[i], tdi, 4);
                d->custom_tdi[i].reversing = tdi[16] >> 7;
                d->custom_tdi[i].direction = tdi[16] >> 6;
            }
        } break;

        case RecEvent_MenuSettings_ActionLog: {
            RecEventData_MenuSettings_ActionLog *d = dst;
            for (u32 i = 0; i < countof(d->actions); ++i) {
                const u8 *action = src + i*8;
                memcpy(&d->actions[i], action, 3); // behavior, min_lstick_x, min_lstick_y
                d->actions[i].fastfall = action[3] >> 7;
                d->actions[i].iasa = action[3] >> 6;
                d->actions[i].min_state_frame = RecConsole_U16(action + 4);
                d->actions[i].state = RecConsole_U16(action + 6);
            }
        } break;

        case RecEvent_MenuSettings_CustomOSDs: {
            RecEventData_MenuSettings_CustomOSDs *d = dst;
            for (u32 i = 0; i < countof(d->states); ++i) d->states[i] = RecConsole_U16(src + i*2);
        } break;

        default: memcpy(dst, src, rec_event_data_sizes[event]); break;
    }
    return true;
}

static bool ApplyOne(const u8 *stream, u32 stream_size, u32 offset, u32 event,
                     bool (*apply_event)(void *data, u32 event)) {
    if (event == RecEvent_Null || event >= RecEvent_Count) return true; // from a newer TM-CE: not known here
    if (offset >= stream_size) return false;

    // An event saved by an older TM-CE can be shorter: what it lacks is zero.
    u32 size = ConsoleSize(event);
    u32 have = stream_size - offset < size ? stream_size - offset : size;
    if (have < size && (event == RecEvent_Savestate_v1 || event == RecEvent_Savestate_v2)) return false;
    u8 *padded = 0;
    const u8 *src = stream + offset;
    if (have < size) {
        padded = calloc(size);
        memcpy(padded, src, have);
        src = padded;
    }

    void *data = calloc(rec_event_data_sizes[event]);
    bool converted = Event(data, src, event);
    if (converted) apply_event(data, event);
    HSD_Free(data);
    if (padded) HSD_Free(padded);
    return converted || event == RecEvent_MatchInit;
}

static bool Apply_v1(const u8 *export, u32 size, bool (*apply_event)(void *data, u32 event)) {
    if (size < CV1_ofst_menusettings + 4) return false;
    u32 recording = RecConsole_U32(export + CV1_ofst_recording);
    u32 settings = RecConsole_U32(export + CV1_ofst_menusettings);
    if (recording >= size || settings >= size || size - settings < sizeof(ExportMenuSettings)) return false;

    u8 *stream = calloc(CR1_SIZE);
    bool ok = Decompress(export + recording, size - recording, stream, CR1_SIZE) == CR1_SIZE
           && ApplyOne(stream, CR1_SIZE, CR1_savestate, RecEvent_Savestate_v1, apply_event);
    for (int i = 0; ok && i < REC_SLOTS_OLD*2; ++i) // the human's six, then the CPU's
        ok = ApplyOne(stream, CR1_SIZE, CR1_hmn_inputs + i*CR1_INPUT_SIZE, RecEvent_RecordingSlot_v1, apply_event);
    HSD_Free(stream);

    if (ok) {
        RecEventData_MenuSettings_Record_v1 record;
        memset(&record, 0, sizeof(record));
        memcpy(&record, export + settings, sizeof(ExportMenuSettings));
        apply_event(&record, RecEvent_MenuSettings_Record_v1);
    }
    return ok;
}

static bool Apply_v2(const u8 *export, u32 size, bool (*apply_event)(void *data, u32 event)) {
    if (size < CV2_HEADER) return false;
    u32 count = RecConsole_U32(export + CM_SIZE);
    u32 stream_size = RecConsole_U32(export + CM_SIZE + 4);
    if (count > MAX_EVENTS || stream_size > MAX_STREAM || size - CV2_HEADER < count*8) return false;
    const u8 *events = export + CV2_HEADER;
    const u8 *offsets = events + count*4;
    const u8 *packed = offsets + count*4;

    u8 *stream = calloc(stream_size + 1);
    bool ok = Decompress(packed, size - (u32)(packed - export), stream, stream_size) == stream_size;
    for (u32 i = 0; ok && i < count; ++i)
        ok = ApplyOne(stream, stream_size, RecConsole_U32(offsets + i*4), RecConsole_U32(events + i*4), apply_event);
    HSD_Free(stream);
    return ok;
}

bool RecConsole_Apply(const u8 *export, u32 size, bool (*apply_event)(void *data, u32 event)) {
    bool ok = false;
    if (size >= CM_SIZE && RecConsole_Is(export))
        ok = RecConsole_U16(export) == 1 ? Apply_v1(export, size, apply_event) : Apply_v2(export, size, apply_event);
    OSReport(ok ? "console recording imported\n" : "console recording: the file is damaged\n");
    return ok;
}
