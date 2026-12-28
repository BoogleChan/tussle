#ifndef MU_TMCE_CONSOLE_H
#define MU_TMCE_CONSOLE_H

/* A console savestate's structs, made native (shim/mu_tmce_console.c), for the Lab's import of recordings exported on
 * a console (src/rec_console.c). `src` is the console's bytes (big-endian, 4-byte pointers) and is only read. */

enum MuTmceConsoleStruct {
    MU_CON_FIGHTER, /* the game's Fighter, without its fighter and state variables */
    MU_CON_ITEM,    /* Item, without its item variables */
    MU_CON_PLAYER,  /* StaticPlayer (a player block) */
    MU_CON_ITEMLINK,
    MU_CON_CAMERA,  /* CmSubject */
};

enum MuTmceConsoleVars {
    MU_CON_FIGHTER_VAR, /* by fighter kind */
    MU_CON_STATE_VAR,   /* by fighter kind and motion state */
    MU_CON_ITEM_VAR,    /* by item kind */
};

/* What a console pointer becomes that the savestate does not keep as an id: a function, the native one; else what the
 * same field holds now in `live` (the running match's struct, or NULL); a joint, else `joint`; objects, NULL. */
typedef struct MuTmceConsoleFrom {
    const unsigned char* live;
    void* joint;
    int unresolved; /* counts functions this build has no address for */
} MuTmceConsoleFrom;

/* The part of a struct from console offset `coff`, `clen` bytes, to `dst`, which holds the native struct from native
 * offset `noff`, `dlen` bytes. Fields that do not fit are left out. */
void mu_tmce_console_copy(int what, const unsigned char* src, unsigned coff, unsigned clen, unsigned char* dst,
                          unsigned noff, unsigned dlen, MuTmceConsoleFrom* from);

/* A variable block. `ids`: the savestate's list of which 4-byte slots hold object ids, `id_count` console VarPtr
 * bytes; `ids_out` gets the same list for the native block's 8-byte slots. */
void mu_tmce_console_vars(int what, int kind, int state, const unsigned char* src, unsigned clen, unsigned char* dst,
                          unsigned dlen, MuTmceConsoleFrom* from, const unsigned char* ids, unsigned char* ids_out,
                          unsigned id_count);

/* After a fighter's fields are native: `cb` its callbacks (Fighter from grab_cb), `cpu` its CPU data (NULL in format
 * 1), `color` its three colour overlays. fp is the live fighter. */
void mu_tmce_console_fighter_fix(void* fp, int state, const unsigned char* console_cb, void* cb, void* cpu, void* color);
int mu_tmce_console_state_ok(void* fp, int state);
void* mu_tmce_console_fighter_joint(void* fp);

/* After an item's fields and variables are native: its disc data, state, script and logic, by its kind. 0 when this
 * match has not loaded that item's data. */
int mu_tmce_console_item_fix(void* item, const unsigned char* console_item);
/* After the item is in the game again with its model: the joints and swinging parts mu_tmce_console_item_fix left out.
 * Does nothing to an item of a savestate made here. */
void mu_tmce_item_new_bones(void* gobj);         /* first: forgets the copied table, so the call below makes one */
void mu_tmce_console_item_spawned(void* gobj);
int mu_tmce_console_item_kind(const unsigned char* console_item);

/* The native function at a console address; NULL when there is none. */
void* mu_tmce_console_function(unsigned address);

#endif
