#!/usr/bin/env python3
"""Makes console-format Training Mode CE exports and the checks for them, then builds and runs the test.

    python src/port/tests/training_ce_console/make_test.py <TM-CE source folder> <work folder>

Where the console keeps each field comes from TM-CE's own headers laid out for the PowerPC (tools/tmce/mextk_layout.py),
not from the tables the importer uses (those come from the decomp's names and the library's debug info). Each field gets
its own value; the test imports the export and reads every field back by its TM-CE name through the native headers. So
a field that the importer puts in the wrong place, or in the wrong byte order, fails.
"""
import os
import random
import re
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..', '..', '..')).replace('\\', '/')
sys.path.insert(0, ROOT + '/tools/tmce')
import mextk_layout as M  # noqa: E402

upstream, work = (os.path.abspath(p).replace('\\', '/') for p in sys.argv[1:3])
os.makedirs(work + '/inc', exist_ok=True)
with open(work + '/inc/mex.h', 'w') as f:
    f.write('#include "%s/MexTK/mex.h"\n#include "%s/src/savestate.h"\n#include "%s/src/rec_data.h"\n'
            % (upstream, upstream, upstream))
    src = open(upstream + '/src/lab_common.h', encoding='utf-8', errors='replace').read()
    f.write(re.search(r'typedef struct LabData\s*\{.*?\}\s*LabData;', src, re.S).group(0).replace('EventDesc', 'void') + '\n')
model = M.Model(M.preprocess(work + '/inc', ROOT + '/tools/tmce/fakeinc'))
rng = random.Random(5)
skipped = []


def flat(tname):
    return [(m['path'], m['cbit'], m['cbits'], m['kind'], m['type'], m['bitfield']) for m in model.flatten(tname)]


def scalar(elem):
    """(size, is a float) of a type name."""
    t = M.c_ast.TypeDecl(None, [], None, M.c_ast.IdentifierType(elem.split()))
    try:
        kind = M.kind_of(model, t)
        return (model.type_layout(t)[0] if kind in ('int', 'flt') else 0), kind == 'flt'
    except KeyError:
        return (4 if elem.startswith('enum') else 0), False


# Where TM-CE's headers and the decomp type the same bytes differently. The importer goes by the decomp, which is what
# the game's own code here reads; TM-CE's name for the bytes then shows them in another order or not at all. (TM-CE's
# code uses none of these.)
NAMED_OTHERWISE = (
    r'coll_data\)?\.(flags1|(ground|rightwall|leftwall|ceil)_(info|unk|type|mat))$'  # one 32-bit word; bits
    r'|hitbox(\[\d\])?\.x134$'                                 # HitCapsule's owner: a pointer, or a flag byte
    r'|flags\)\.x221[1-7]$|dmg\)\.x18(d4|e8)$|grab\)\.x1a50$|smash\)\.x212c$'     # words of bits and bytes
    r'|leader_log\[\d+\]\.x8$'                                 # four bytes
    r'|player_?block\.(damage|initialDamage|falls|selfDestructs|stocks|coins_curr)'   # TM-CE has these 4 bytes early
    r'|playerblock\.(stats\.(x|time)[\w.]+|stale_moves\.queue)'  # words; pairs in the other order
    r'|item_state\[\d\]\.data\.(x28|x5c8|hurt_num|hitbox\[\d\]\.x44|dmg\.xc8c|xd90|xda[6-9]|itcmd_var\.flag5'  # bytes, bits; x28 set below
    r'|effect\.(x1c|x20|lifetime)|xbec|xbf\w|xc[01]\w|ecb_\w+)$'  # item ECBs: big-endian natively too (itECB, DISC_STRUCT)
    r'|item_link_state\[\d\]\.data\.x2C_flags$')               # eight one-bit fields


def fill(buf, base, tname, prefix, checks, skip, fixed={}):
    """Gives each field of a console struct in buf a value, and a check of it under its name."""
    used = set()
    n = [0]
    for name, off, bits, kind, ttext, isbit in flat(tname):
        if not name or re.search(skip, name) or kind in ('agg', 'ptr', 'other') or '*' in ttext:
            continue
        span = set(range(off, off + bits))
        if not span or used & span:
            continue
        elem = ttext.split('[')[0].replace('%s', '').strip()
        dims = kind == 'arr'
        if dims and scalar(elem)[0] == 0:
            continue
        used |= span
        n[0] += 1
        if isbit:
            v = fixed.get(name, rng.getrandbits(bits))
            for i in range(bits):
                b = base * 8 + off + i
                if v >> (bits - 1 - i) & 1:
                    buf[b // 8] |= 0x80 >> (b % 8)
            checks.append(('BITS', prefix + name, v, bits))
            continue
        size, is_float = scalar(elem)
        if size not in (1, 2, 4, 8) or bits % (size * 8):
            skipped.append((prefix + name, ttext))
            continue
        count = bits // 8 // size if dims else 1
        for i in range(count):
            at = base + off // 8 + i * size
            idx = '[%d]' % i if dims else ''
            if name in fixed:
                v = fixed[name]
            elif is_float:
                v = float(rng.randrange(1, 1 << 22)) / 4
            else:
                v = rng.randrange(1, 1 << (size * 8 - 1) if size < 4 else 1 << 30)
            struct.pack_into('>f' if is_float else {1: '>B', 2: '>H', 4: '>I', 8: '>Q'}[size], buf, at, v)
            if ttext.count('[') > 1:
                continue
            checks.append(('FLT' if is_float else 'INT', prefix + name + idx, v, size * 8))
    return n[0]


def off(tname, member):
    return next(m['cbit'] for m in model.flatten(tname) if m['path'] == member) // 8


def size(tname):
    return model.type_layout(model.typedefs[tname])[0]


def word(buf, at, v):
    struct.pack_into('>I', buf, at, v & 0xFFFFFFFF)


FT_SKIP = r'^(fighter_var|state_var|color|playerblock|player_block|is_exist|state_id|coll_data\.joint|XRotN_rot)'
PAUSE = 14  # a common motion state


def fighters(ver, buf, ft_at, tdata, tply, checks, idword):
    for ply in (0, 1):
        base = ft_at + ply * size(tply)
        word(buf, base, 1)
        word(buf, base + 4, PAUSE)
        d = 'st->ft_state[%d].data[0].' % ply
        checks.append(('INT', d + 'state_id', PAUSE, 32))
        fill(buf, base, tdata, d, checks, FT_SKIP, {'flags.is_robj_child': 0})
        for hb, n in (('hitbox', 4), ('throw_hitbox', 2), ('thrown_hitbox', 1)):
            for k in range(n):
                nm = hb + ('[%d]' % k if n > 1 else '')
                word(buf, base + off(tdata, nm + '.bone'), idword('bone', k + 3))
                checks.append(('ID', d + nm + '.bone', idword('bone', k + 3), ver))
                word(buf, base + off(tdata, nm + '.victims[1].data'), idword('ft', 1 - ply))
                checks.append(('ID', d + nm + '.victims[1].data', idword('ft', 1 - ply), ver))
        for m in ('grab.attacker', 'dmg.hit_log.source'):
            word(buf, base + off(tdata, m), idword('ft', 1 - ply))
            checks.append(('ID', d + m, idword('ft', 1 - ply), ver))
        # a callback, and Fox's variables, all numbers
        word(buf, base + off(tdata, 'cb'), 0x80123450)
        checks.append(('FN', d + 'cb', 0x80123450, 0))
        for k in range(18):
            struct.pack_into('>f', buf, base + off(tdata, 'state_var') + k * 4, 100.5 + k + ply)
            checks.append(('VARF', d + 'state_var', 100.5 + k + ply, k))
        word(buf, base + off(tdata, 'color'), 0x55555555)


def idv2(kind, i):
    return 0x01000000 | i << 8 if kind == 'bone' else MP[kind] << 24 | i << 16


def idv1(kind, i):
    return i if kind == 'bone' else i << 4


MP = {'ft': 8, 'it': 9, 'link': 10}
def stale(buf, at, d, checks):
    word(buf, at, 7)
    checks.append(('INT', d + 'stale_queue[0]', 7, 32))
    for k in range(10):
        struct.pack_into('>HH', buf, at + 4 + k * 4, 40 + k, 900 + k)
        checks.append(('INT', d + 'stale_queue[%d]' % (k + 1), 40 + k | 900 + k << 16, 32))


def savestate_v2():
    b, checks = bytearray(size('Savestate_v2')), []
    b[0:4] = bytes([2, 0, 0, 1])
    word(b, 4, 1234)
    checks.append(('INT', 'st->header.frame', 1234, 32))
    ev = off('Savestate_v2', 'event_data')
    fill(b, ev, 'LabData', '((LabData *)st->event_data)->', checks, r'eventInfo|defu')
    ft = off('Savestate_v2', 'ft_state')
    fighters(2, b, ft, 'FtSaveStateData_v2', 'FtSaveState_v2', checks, idv2)
    for ply in (0, 1):
        at = ft + ply * size('FtSaveState_v2')
        d = 'st->ft_state[%d].' % ply
        fill(b, at + off('FtSaveState_v2', 'playerblock'), 'Playerblock', d + 'playerblock.', checks, r'gobj|^x')
        stale(b, at + off('FtSaveState_v2', 'stale_queue'), d, checks)
        word(b, at + off('FtSaveStateData_v2', 'item.held'), idv2('it', 0))
        checks.append(('ID', d + 'data[0].item.held', idv2('it', 0), 2))
    # two items: a Fox laser and a Mario fireball kind, the second hanging from the first
    items = off('Savestate_v2', 'item_state')
    for k, kind in enumerate((ITEM_A, ITEM_B)):
        at = items + k * size('ItemSaveState_v2')
        d = 'st->item_state[%d].' % k
        word(b, at, 1)
        gobj(b, at + off('ItemSaveState_v2', 'gobj'), 'GOBJSaveState_v2', 6, 9, d + 'gobj.', checks)
        fill(b, at + off('ItemSaveState_v2', 'jobj'), 'JOBJSaveState_v2', d + 'jobj.', checks, r'^$')
        data = at + off('ItemSaveState_v2', 'data')
        fill(b, data, 'ItemData', d + 'data.', checks,
             r'^(item_var|color|kind|state$|anim_id|x374|dynam|bone|xb68|xb6|xb7|xb8|xb9|xba|coll_data\.joint)', {})
        word(b, data + off('ItemData', 'kind'), kind)
        checks.append(('INT', d + 'data.kind', kind, 32))
        for m, i in (('fighter_gobj', idv2('ft', 1)), ('dmg.source_fighter', idv2('ft', 0)), ('dmg.source_item', idv2('it', 1 - k)),
                     ('hitbox[2].bone', idv2('bone', 1)), ('it_hurt[1].jobj', idv2('bone', 2))):
            word(b, data + off('ItemData', m), i)
            checks.append(('ID', d + 'data.' + m, i, 2))
        word(b, data + 0xC4, 0x80E00000)          # the article
        word(b, data + 0x52C, 0x80E01230)         # a place in its file: the script
        word(b, data + 0x28, 0xFFFFFFFF)          # no animation
        b[data + 0xB68] = 0
        # item variables: words, and an id where the kind keeps an object
        var = data + 0xDD4
        for w in range(0x1F8 // 4):
            word(b, var + w * 4, 0)
        if kind == ITEM_B:
            word(b, var + VAR_B[0], idv2('ft', 1))
            b[at + off('ItemSaveState_v2', 'var_ptrs')] = 0x80 | VAR_B[0] // 4
    links = off('Savestate_v2', 'item_link_state')
    for k in range(3):
        at = links + k * size('ItemLinkSaveState_v2')
        d = 'st->item_link_state[%d].' % k
        word(b, at, 1)
        gobj(b, at + off('ItemLinkSaveState_v2', 'gobj'), 'GOBJSaveState_v2', 7, 10, d + 'gobj.', checks)
        fill(b, at + off('ItemLinkSaveState_v2', 'data'), 'ItemLinkData', d + 'data.', checks, r'coll_data\.joint')
        word(b, at + off('ItemLinkSaveState_v2', 'parent_item'), idv2('it', 0))
        word(b, at + off('ItemLinkSaveState_v2', 'parent_fighter'), idv2('ft', 1))
        word(b, at + off('ItemLinkSaveState_v2', 'parent_item_attributes_jobj_desc_idx'), 5)
        data = at + off('ItemLinkSaveState_v2', 'data')
        for m, i in (('prev', idv2('link', k - 1) if k else 0), ('next', idv2('link', k + 1) if k < 2 else 0),
                     ('x1D4_JObj', idv2('bone', 9)), ('x1D0_GObj', idv2('ft', 1))):
            word(b, data + off('ItemLinkData', m), i)
            checks.append(('ID', d + 'data.' + m, i, 2))
    return b, checks


def gobj(b, at, t, cls, plink, d, checks):
    fill(b, at, t, d, checks, r'^(proc|entity_class|p_link|gx_link)')
    struct.pack_into('>H', b, at, cls)
    b[at + 2] = plink
    b[at + 3] = 6
    for m, a in (('gx_cb', 0x80267110), ('destructor_function', 0x80267114), ('proc[0]', 0x80267118), ('proc[1]', 0x8026711C)):
        o = off(t, m.split('[')[0]) + (4 if m == 'proc[1]' else 0)
        word(b, at + o, a)
        checks.append(('FN', d + m, a, 0))
    o = off(t, 'proc_s_link')
    b[at + o], b[at + o + 1] = 3, 5
    checks.append(('INT', d + 'proc_s_link[1]', 5, 8))
    b[at + off(t, 'proc_flags')] = 0x80 | 0x20 | 0x04     # 1, 0, pair 2, pair 1
    checks.append(('INT', d + 'proc_flags[0]', 1 | 2 << 2 | 1 << 4, 8))


def savestate_v1():
    b, checks = bytearray(size('Savestate_v1')), []
    word(b, 0, 1)
    word(b, 4, 77)
    checks.append(('INT', 'st->header.frame', 77, 32))
    fill(b, off('Savestate_v1', 'event_data'), 'LabData', '((LabData *)st->event_data)->', checks, r'eventInfo|defu')
    ft = off('Savestate_v1', 'ft_state')
    fighters(1, b, ft, 'FtSaveStateData_v1', 'FtSaveState_v1', checks, idv1)
    for ply in (0, 1):
        at = ft + ply * size('FtSaveState_v1')
        d = 'st->ft_state[%d].' % ply
        # its fields, by the names format 1 gives them
        for nm, o, bits, kind, t, isbit in flat('FtSaveState_v1'):
            if not nm.startswith('player_block.') or isbit or kind not in ('int', 'flt') or re.search(r'\.x\w\w$', nm):
                continue
            sz = bits // 8
            v = float(rng.randrange(1, 1 << 20)) if kind == 'flt' else rng.randrange(1, 1 << (sz * 8 - 1) if sz < 4 else 1 << 30)
            struct.pack_into('>f' if kind == 'flt' else {1: '>B', 2: '>H', 4: '>I'}[sz], b, at + o // 8, v)
            checks.append(('FLT' if kind == 'flt' else 'INT', d + nm, v, bits))
        stale(b, at + off('FtSaveState_v1', 'stale_queue'), d, checks)
    return b, checks


def lz77(data):
    """TM-CE's packing: any earlier 255 bytes, 8-bit lengths; a coarse search is enough."""
    out = bytearray(struct.pack('>IB', len(data), 8))
    pos, n = 0, len(data)
    while pos < n:
        best, back = 0, 0
        for d in (1, 2, 4, 6, 8, 12, 24, 36, 60, 120):
            if d > pos:
                break
            k = 0
            while k < 255 and pos + k < n - 1 and data[pos + k] == data[pos + k - d]:
                k += 1
            if k > best:
                best, back = k, d
        out += struct.pack('>HB', back << 8 | best - 1 if best else 0, data[pos + best])
        pos += best + 1
    return bytes(out)


def metadata(version):
    b = bytearray(size('ExportMetadata'))
    struct.pack_into('>HHH', b, 0, version, 96, 72)
    b[6], b[8], b[9], b[10], b[11] = 0x80, 2, 1, 20, 3
    struct.pack_into('>HH', b, 12, 31, 36)
    b[16], b[17] = 12, 21
    struct.pack_into('>H', b, 18, 2024)
    b[off('ExportMetadata', 'filename'):off('ExportMetadata', 'filename') + 5] = b'Test1'
    return b


def slot(ply, idx):
    b = bytearray(struct.pack('>BBHi', ply, idx, 1800, 60 + idx))
    for k in range(3600):
        b += struct.pack('>BbbbbB', (0x41 + k + ply * 3) & 0xFF, k % 80, -(k % 70), idx, -idx, (k * 3 + ply) & 0xFF)
    return bytes(b)


def build_v2(state):
    ev = [(1, bytes(size('MatchInit'))), (3, bytes(state))]
    ev += [(5, slot(p, i)) for p in (0, 1) for i in range(3)]
    ev += [(6, struct.pack('>HHi', 3000, 0, 55) + b''.join(struct.pack('>I', 0x10203040 + i) for i in range(3600)))]
    ev += [(8, bytes(range(1, 34)) + b'\0' * 3), (9, bytes(range(1, 85)))]
    tdi = struct.pack('>5B3x', 1, 2, 3, 4, 2)
    for i in range(10):
        tdi += struct.pack('>4fI', i + .25, -i - .5, .125 * i, -.75, (0x80000000 if i & 1 else 0) | (0x40000000 if i & 2 else 0))
    ev += [(10, tdi), (13, b''.join(struct.pack('>BbbBHH', i, -5 - i, 7, 0x40 if i & 1 else 0x80, 300 + i, 1000 + i) for i in range(10)))]
    ev += [(14, struct.pack('>8h', 14, 300, 20, -1, -1, -1, -1, -1)), (99, b'later')]
    stream, offs = b'', []
    for _, d in ev:
        stream += b'\0' * (-len(stream) % 4)
        offs.append(len(stream))
        stream += d
    head = metadata(2) + struct.pack('>II', len(ev), len(stream))
    head += b''.join(struct.pack('>I', e) for e, _ in ev) + b''.join(struct.pack('>I', o) for o in offs)
    return bytes(head) + lz77(stream)


def build_v1(state):
    rec = bytearray(size('MatchInit')) + state
    for i in range(12):
        rec += struct.pack('>ii', 10 + i, 500 + i) + slot(i // 6, i % 6)[8:]
    assert len(rec) == size('RecordingSave_v1'), (len(rec), size('RecordingSave_v1'))
    shot = b'\x12\x34' * 40
    packed = lz77(bytes(rec))
    at = size('ExportMetadata') + 12
    head = metadata(1) + struct.pack('>III', at, at + len(shot), at + len(shot) + len(packed))
    return bytes(head) + shot + packed + bytes([1, 2, 3, 4, 1, 0])


ITEM_A, ITEM_B = 54, 58            # Fox's laser; Link's bomb
VAR_B = (0x10, 0x10)       # where the bomb keeps an object (con_iv_linkbomb)


def emit(name, ver, checks):
    out = ['static void %s(Savestate_v%d *st)\n{\n' % (name, ver)]
    for kind, path, v, x in checks:
        # what the loader copies whole into the live fighter is laid out as that has it (rec_console.c LIVE)
        path = re.sub(r'^(st->ft_state\[\d\]\.data\[0\])\.(phys|input|coll_data|flags|ftcmd_var|dmg|grab|jump|smash|hurt|shield|'
                      r'shield_bubble|reflect_bubble|absorb_bubble|reflect_hit|absorb_hit|cb|cpu|wall)\.', r'LIVE(\1, \2).', path)
        if re.search(NAMED_OTHERWISE, re.sub(r'(\[\d+\])+$', '', path)):
            continue
        if kind == 'FLT':
            out.append('    FLT(%s, %r);\n' % (path, v))
        elif kind in ('INT', 'BITS'):
            out.append('    INT(%s, %#xULL, %d);\n' % (path, v, x))
        elif kind == 'ID':
            out.append('    ID%d(%s, %#xU);\n' % (x, path, v))
        elif kind == 'FN':
            out.append('    FN(%s, %#xU);\n' % (path, v))
        elif kind == 'VARF':
            out.append('    VARF(%s, %d, %r);\n' % (path, x, v))
    out.append('}\n')
    return ''.join(out)


def main():
    s2, c2 = savestate_v2()
    s1, c1 = savestate_v1()
    open(work + '/v2.recdata', 'wb').write(build_v2(s2))
    open(work + '/v1.recdata', 'wb').write(build_v1(s1))
    with open(work + '/checks.inc', 'w', newline='\n') as f:
        f.write(emit('checks_v2', 2, c2) + emit('checks_v1', 1, c1))
    lab = open(ROOT + '/src/sourceport/game/training_ce/src/lab.c', encoding='utf-8', errors='replace').read()
    fn = re.search(r'void RecConsole_LabData\(.*?\n\}\n', lab, re.S).group(0)
    open(work + '/labdata.inc', 'w', newline='\n').write(fn)
    print('fields checked: format 2 %d, format 1 %d; left out: %s' % (len(c2), len(c1), sorted({t for _, t in skipped})))


def build():
    """The importer as the library has it, with the test around it."""
    game = ROOT + '/src/sourceport/game'
    decomp = ROOT + '/src/sourceport/extern/melee'
    module = ('-O2 -g0 -funsigned-char -fno-strict-aliasing -fwrapv -mno-ms-bitfields -mcmodel=small -fno-builtin '
              '-ffp-contract=on -w -std=gnu11 -DMU_NATIVE -I%s/include -I%s' % (game, work)).split()
    lib = ('-DBUILD_VERSION=0 -DMU_NATIVE -DVERSION_GALE01 -I{g}/include -I{g}/training_ce/include -I{d}/src -I{d}/src/MSL '
           '-I{d}/libs/dolphin/include -I{d}/libs/dolphin/src/dolphin -I{g}/include_stub -I{r}/src/port/runtime/abi '
           '-std=gnu11 -O2 -include {g}/include/mu_native.h -mno-ms-bitfields -fno-strict-aliasing -fwrapv -fno-builtin '
           '-fexec-charset=CP932 -w').format(g=game, d=decomp, r=ROOT).split()
    # a few console fields have no native name (padding, or part of a wider native field): say which, and leave them out
    text = open(work + '/checks.inc').read()
    probe = subprocess.run(['gcc', '-fsyntax-only', '-fmax-errors=0'] + module + [HERE.replace('\\', '/') + '/test_import.c'],
                           capture_output=True, text=True).stderr
    drop = {int(n) for n in re.findall(r'checks\.inc:(\d+):\d+: error: .* has no member', probe)}
    if drop:
        lines = text.split('\n')
        print('no native name: ' + ', '.join(sorted({re.sub(r'\[\d+\]', '', lines[n - 1].split('(', 1)[1].split(',')[0]) for n in drop})))
        open(work + '/checks.inc', 'w', newline='\n').write('\n'.join(l for i, l in enumerate(lines, 1) if i not in drop))
    jobs, objs = [], []
    for flags, src in ((module, game + '/training_ce/src/rec_console.c'), (module, game + '/training_ce/src/rec_data.c'),
                       (module + ['-O1', '-fno-inline', '-fno-tree-vrp'], HERE.replace('\\', '/') + '/test_import.c'), (lib, game + '/training_ce/shim/mu_tmce_console.c'),
                       (lib, HERE.replace('\\', '/') + '/test_game.c'), (['-O2'], HERE.replace('\\', '/') + '/test_io.c')):
        obj = work + '/' + os.path.basename(src)[:-2] + '.o'
        objs.append(obj)
        jobs.append(subprocess.Popen(['gcc', '-c'] + flags + [src, '-o', obj]))
    if any([j.wait() for j in jobs]):
        raise SystemExit(1)
    # the game's own names for what TM-CE calls otherwise
    names = dict(l.split()[:2] for l in open(game + '/training_ce/MexTK/mextk_redefine.txt') if len(l.split()) == 2)
    for o in objs[:3]:
        wants = [l.split()[1] for l in subprocess.run(['nm', o], capture_output=True, text=True).stdout.splitlines()
                 if l.split()[0] == 'U']
        subprocess.check_call(['objcopy'] + ['--redefine-sym=%s=%s' % (w, names[w]) for w in wants if w in names] + [o])
    exe = work + '/test_import.exe'
    subprocess.check_call(['gcc', '-static', '-Wl,--image-base,0x10000000', '-Wl,--disable-dynamicbase',
                           '-Wl,--disable-high-entropy-va', '-o', exe] + objs)
    raise SystemExit(subprocess.call([exe, work]))


main()
build()
