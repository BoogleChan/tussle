#!/usr/bin/env python3
"""The layouts Training CE needs to read a recording exported on a console (training_ce/shim/mu_tmce_console.c).

    python tools/tmce/gen_console_tables.py <melee_game.dbg> <TM-CE source folder>

Writes, in src/sourceport/game/training_ce/:
  shim/mu_tmce_console_tables.inc   console -> native, field by field, for the game's structs (gdb, from the native
                                    library's debug info). Run again when one of those structs changes: the
                                    file's own size checks stop the build until then.
  src/rec_console_layout.h          where TM-CE's console build keeps each part of its savestates (devkitPPC compiles
                                    TM-CE's own headers). A file format: it only changes with a new TM-CE format.
"""
import os
import re
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', 'src', 'sourceport', 'game', 'training_ce')
GCC = os.environ.get('PPC_GCC', 'C:/devkitPro/devkitPPC/bin/powerpc-eabi-gcc.exe')

FT = ('phys input coll_data color hitbox throw_hitbox thrown_hitbox flags fighter_var state_var ftcmd_var dmg grab cpu '
      'wall item jump smash hurt shield shield_bubble reflect_bubble absorb_bubble reflect_hit absorb_hit cb').split()
V1_LACKS = {'cpu', 'wall', 'item'}
ITEM = {  # the pointers a savestate keeps as ids (savestate_v2.c), by their places in the game's Item
    'ITEM': 'item', 'XC90': 'dmg.xc90', 'SOURCE_FIGHTER': 'dmg.source_fighter', 'SOURCE_ITEM': 'dmg.source_item',
    'REFLECT': 'dmg.reflect', 'HIT_FIGHTER': 'hit_fighter', 'DETECTED': 'detected_fighter', 'UNK': 'unk_fighter',
    'GRABBED': 'grabbed_fighter', 'ATTACKER': 'attacker_item', 'FIGHTER': 'fighter_gobj', 'COLL': 'coll_data.gobj',
    'HIT_BONE': 'hitbox[0].bone', 'HURT_BONE': 'it_hurt[0].jobj', 'VAR': 'item_var',
}


def console_layout(upstream):
    rows = []

    def off(name, t, m):
        rows.append((name, '__builtin_offsetof(%s, %s)' % (t, m)))

    def size(name, e):
        rows.append((name, 'sizeof(%s)' % e))

    for m in FT:
        off('CFT_' + m, 'FighterData', m)
    for v in (1, 2):
        t = 'FtSaveStateData_v%d' % v
        for m in ['is_exist', 'ecb_bot_lock_frames', 'camera_subject'] + (['ledge_cooldown', 'jab2_timer', 'fighter_var_ptrs',
                                                                          'state_var_ptrs'] if v == 2 else []) + FT:
            if v == 1 and m in V1_LACKS:
                continue
            off('C%d_%s' % (v, m), t, m)
            size('C%dS_%s' % (v, m), '((%s *)0)->%s' % (t, m))
        size('C%d_FT_SIZE' % v, t)
        s = 'FtSaveState_v%d' % v
        off('C%d_PLAYER' % v, s, 'playerblock' if v == 2 else 'player_block')
        size('C%d_PLAYER_SIZE' % v, '((%s *)0)->%s' % (s, 'playerblock' if v == 2 else 'player_block'))
        off('C%d_STALE' % v, s, 'stale_queue')
        size('C%d_PLY_SIZE' % v, s)
        off('C%d_EVENT' % v, 'Savestate_v%d' % v, 'event_data')
        off('C%d_FT_STATE' % v, 'Savestate_v%d' % v, 'ft_state')
        size('C%d_SIZE' % v, 'Savestate_v%d' % v)
    off('C2_ITEMS', 'Savestate_v2', 'item_state')
    off('C2_LINKS', 'Savestate_v2', 'item_link_state')
    off('C2_STAGE', 'Savestate_v2', 'stage_state')
    for m in 'gobj jobj attached attached_to var_ptrs data'.split():
        off('CI_' + m, 'ItemSaveState_v2', m)
    size('CI_SIZE', 'ItemSaveState_v2')
    size('CI_DATA_SIZE', 'ItemData')
    for m in 'gobj jobj parent_fighter parent_item parent_item_attributes_jobj_desc_idx data'.split():
        off('CL_' + m, 'ItemLinkSaveState_v2', m)
    size('CL_SIZE', 'ItemLinkSaveState_v2')
    size('CL_DATA_SIZE', 'ItemLinkData')
    for m in 'prev next coll_data.gobj x1D0_GObj x1D4_JObj'.split():
        off('CLD_' + m.replace('.', '_'), 'ItemLinkData', m)
    for m in 'entity_class p_link gx_cb cobj_links destructor_function proc proc_s_link proc_flags'.split():
        off('CG_' + m, 'GOBJSaveState_v2', m)
    size('CG_SIZE', 'GOBJSaveState_v2')
    size('CJ_SIZE', 'JOBJSaveState_v2')
    for k, m in ITEM.items():
        off('CID_' + k, 'ItemData', m)
    size('CID_HIT_SIZE', '((ItemData *)0)->hitbox[0]')
    size('CID_HURT_SIZE', '((ItemData *)0)->it_hurt[0]')
    size('CID_VAR_SIZE', '((ItemData *)0)->item_var')
    size('CH_SIZE', 'ftHit')
    off('CH_BONE', 'ftHit', 'bone')
    off('CH_VICTIMS', 'ftHit', 'victims')
    size('CH_VICTIM_SIZE', '((ftHit *)0)->victims[0]')
    off('CH_VICTIM_DATA', 'ftHit', 'victims[0].data')
    for m in 'held held_2 held_3 head held_special'.split():
        rows.append(('CFI_' + m, '__builtin_offsetof(FighterData, item.%s) - __builtin_offsetof(FighterData, item)' % m))
    for m in 'attacker victim'.split():
        rows.append(('CFG_' + m, '__builtin_offsetof(FighterData, grab.%s) - __builtin_offsetof(FighterData, grab)' % m))
    rows.append(('CFD_SOURCE', '__builtin_offsetof(FighterData, dmg.hit_log.source) - __builtin_offsetof(FighterData, dmg)'))
    rows.append(('CFF_KIND', '__builtin_offsetof(FighterData, kind)'))
    for m in 'version image_width image_height hmn stage_external stage_internal month year filename'.split():
        off('CM_' + m, 'ExportMetadata', m)
    size('CM_SIZE', 'ExportMetadata')
    size('CV2_HEADER', 'ExportData_v2')
    for m in 'ofst_screenshot ofst_recording ofst_menusettings'.split():
        off('CV1_' + m, 'ExportHeader_v1', 'lookup.' + m if LOOKUP else m)
    size('CR1_SIZE', 'RecordingSave_v1')
    for m in 'match_data savestate hmn_inputs cpu_inputs'.split():
        off('CR1_' + m, 'RecordingSave_v1', m)
    size('CR1_INPUT_SIZE', 'RecInputData_v1')
    size('CR1_MATCHINIT_SIZE', 'MatchInit')

    with tempfile.TemporaryDirectory() as tmp:
        src, obj, raw = (os.path.join(tmp, n) for n in ('l.c', 'l.o', 'l.bin'))
        with open(src, 'w') as f:
            f.write('#include "savestate.h"\n#include "rec_data.h"\n__attribute__((section(".layout"))) const unsigned layout[] = {\n')
            f.write(''.join('    %s,\n' % e for _, e in rows) + '};\n')
        subprocess.check_call([GCC, '-c', '-mogc', '-mcpu=750', '-meabi', '-mhard-float', '-w', '-I' + upstream + '/MexTK',
                               '-I' + upstream + '/src', src, '-o', obj])
        subprocess.check_call([GCC.replace('gcc.exe', 'objcopy.exe'), '-O', 'binary', '-j', '.layout', obj, raw])
        data = open(raw, 'rb').read()
    values = struct.unpack('>%dI' % len(rows), data[:4 * len(rows)])
    with open(os.path.join(OUT, 'src', 'rec_console_layout.h'), 'w', newline='\n') as f:
        f.write('/* Generated by tools/tmce/gen_console_tables.py from TM-CE\'s headers with devkitPPC; do not edit.\n'
                ' * Where a console-made savestate or export keeps each part, in bytes: C1_/C2_ the savestate formats 1 and 2,\n'
                ' * CFT_ the game\'s fighter, CI_/CL_ items and item links, CM_ the export\'s header. */\n'
                '#ifndef REC_CONSOLE_LAYOUT_H\n#define REC_CONSOLE_LAYOUT_H\n\n')
        for (n, _), v in zip(rows, values):
            f.write('#define %s %#x\n' % (n, v))
        f.write('\n#endif\n')
    return dict(zip((n for n, _ in rows), values))


def main():
    global LOOKUP
    dbg, upstream = sys.argv[1], sys.argv[2]
    LOOKUP = bool(re.search(r'\}\s*lookup;', open(os.path.join(upstream, 'src', 'rec_data.h')).read()))
    env = dict(os.environ, CONSOLE_TABLES_OUT=os.path.join(OUT, 'shim', 'mu_tmce_console_tables.inc'))
    env.pop('PYTHONHOME', None)
    subprocess.check_call(['gdb', '-nx', '-batch', '-x', os.path.join(HERE, 'gdb_console_tables.py'), dbg], env=env)
    v = console_layout(upstream)
    print('console savestate: v1 %#x v2 %#x' % (v['C1_SIZE'], v['C2_SIZE']))


if __name__ == '__main__':
    main()
