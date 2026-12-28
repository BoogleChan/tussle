# Run inside gdb (tools/tmce/gen_console_tables.py does it): writes the tables that turn a console savestate's bytes
# into the native library's, src/sourceport/game/training_ce/shim/mu_tmce_console_tables.inc.
#
# Each row moves one run of fields: console place -> native place, and how. The console places are modelled from the
# library's own debug info (tools/fieldmap/gdb_layout.py: 4-byte pointers, big-endian). How a field is stored natively
# is not assumed but probed: gdb reads a field out of bytes with one bit set, so the few structs the native build keeps
# big-endian (DISC_STRUCT) and the order of its bitfields come out as the compiler laid them.
import os
import re
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'fieldmap'))
os.environ['ALIAS_MAIN'] = '0'
import gdb_layout as L  # noqa: E402
import gdb  # noqa: E402

OUT = os.environ['CONSOLE_TABLES_OUT']
STRUCT, UNION, ARRAY, PTR, FLT = (gdb.TYPE_CODE_STRUCT, gdb.TYPE_CODE_UNION, gdb.TYPE_CODE_ARRAY,
                                  gdb.TYPE_CODE_PTR, gdb.TYPE_CODE_FLT)
errors = []


def strip(t):
    return t.strip_typedefs()


def probe_scalar(parent, field, size, index=None):
    """'le' or 'be': how `parent` stores the scalar member `field` (its first element for an array)."""
    if size == 1:
        return 'be'
    off = field.bitpos // 8
    ft = strip(field.type)
    while ft.code == ARRAY:
        ft = strip(ft.target())
    pattern = b'\x3f\x80\x00\x00' if ft.code == FLT and size == 4 else \
        b'\x3f\xf0' + b'\x00' * 6 if ft.code == FLT else b'\x00' * (size - 1) + b'\x01'
    got = []
    for order, data in (('be', pattern), ('le', pattern[::-1])):
        buf = bytearray(parent.sizeof)
        buf[off:off + size] = data
        v = gdb.Value(bytes(buf), parent)[field]
        while strip(v.type).code == ARRAY:
            v = v[strip(v.type).range()[0]]
        if (float(v) if ft.code == FLT else int(v)) == 1:
            got.append(order)
    if len(got) != 1:
        errors.append('probe %s.%s %s' % (parent, field.name, got))
        return 'le'
    return got[0]


def probe_bits(parent, field, coff):
    """-> ('le', lowest native bit) or ('be', position counted from each byte's top bit)."""
    w, n = field.bitsize, field.bitpos
    where = {}
    lo, hi = max(0, n // 8 - 4) * 8, min(parent.sizeof, n // 8 + 8) * 8
    for b in range(lo, hi):
        buf = bytearray(parent.sizeof)
        buf[b // 8] = 1 << (b % 8)
        v = int(gdb.Value(bytes(buf), parent)[field]) & ((1 << w) - 1)
        if v:
            where[v.bit_length() - 1] = b
    if sorted(where) != list(range(w)):
        errors.append('bits %s.%s %s' % (parent, field.name, where))
        return ('le', n)
    if w > 1 or parent_order(parent) == 'le':
        if all(where[k] == where[0] + k for k in range(w)) and (w > 1 or parent_order(parent) == 'le'):
            return ('le', where[0])
    top = [(b // 8) * 8 + 7 - b % 8 for b in (where[k] for k in range(w))]
    if all(top[k] == top[0] - k for k in range(w)):
        return ('be', top[w - 1])
    errors.append('bit order %s.%s %s' % (parent, field.name, where))
    return ('le', n)


orders = {}


def parent_order(parent):
    """A struct of one-bit fields: which end the first of a byte is at."""
    k = str(parent) + str([f.name for f in parent.fields()][:4])
    if k not in orders:
        orders[k] = 'le'
        for f in parent.fields():
            if f.bitsize:
                buf = bytearray(parent.sizeof)
                b = f.bitpos
                buf[b // 8] = 1 << (b % 8)
                v = int(gdb.Value(bytes(buf), parent)[f]) & 1
                orders[k] = 'le' if v and f.bitpos % 8 == b % 8 else 'be'
                break
    return orders[k]


# Which view of a union to follow, by the end of its path.
VIEW = [
    (r'\.x28_colanim$', 'i'), (r'\.x18d4$', 0), (r'\.xD90$', 0), (r'\.x2070$', 0), (r'\.xCBC$', 0),
    (r'\.xD\w\w_flag$', 1), (r'\.x21FC_flag$', 1),
]


def leaf(rows, kind, c, n, count, path, w=0):
    rows.append(dict(kind=kind, c=c, n=n, count=count, path=path, w=w))


def scalar(rows, parent, field, t, cbyte, nbyte, count, cstride, nstride, path):
    s = strip(t)
    cs = L.cl(t)[0]
    if s.code == PTR:
        target = strip(s.target())
        k = 'FN' if target.code == gdb.TYPE_CODE_FUNC else \
            'JOBJ' if str(target) == 'struct HSD_JObj' else \
            'OBJ' if str(target) in ('struct HSD_GObj', 'struct Item', 'struct ItemLink', 'struct Fighter') else 'PTR'
        for i in range(count):
            leaf(rows, k, cbyte + i * 4, nbyte + i * 8, 1, path)
        return
    order = probe_scalar(parent, field, s.sizeof)
    if cs != s.sizeof:
        if (cs, s.sizeof, order) != (4, 8, 'le'):
            errors.append('size %s %d %d' % (path, cs, s.sizeof))
        for i in range(count):
            leaf(rows, 'WIDE', cbyte + i * 4, nbyte + i * 8, 1, path)
        return
    kind = 'RAW' if order == 'be' else {2: 'SW2', 4: 'SW4', 8: 'SW8'}[cs]
    leaf(rows, kind, cbyte, nbyte, count * (cs if kind == 'RAW' else 1), path)


def walk(rows, t, cbyte, nbyte, path, skip=()):
    s = strip(t)
    if s.code == STRUCT or s.code == UNION:
        if L.is_discptr(s):
            leaf(rows, 'DISC', cbyte, nbyte, 1, path)
            return
        if s.code == UNION:
            pick(rows, s, cbyte, nbyte, path, skip)
            return
        for f, coff, noff, _ in L.struct_layout(s)[2]:
            p = path + ('.' + f.name if f.name else '')
            if f.bitsize:
                order, bit = probe_bits(s, f, coff)
                leaf(rows, 'BITLE' if order == 'le' else 'BITBE', cbyte * 8 + coff, nbyte * 8 + bit, 1, p, f.bitsize)
            else:
                member(rows, s, f, cbyte + coff // 8, nbyte + noff // 8, p, skip)
        return
    errors.append('walk %s %s' % (path, t))


def member(rows, parent, f, cbyte, nbyte, p, skip):
    if p in skip:
        return
    s = strip(f.type)
    if s.code == ARRAY:
        array(rows, parent, f, f.type, cbyte, nbyte, p, skip)
    elif s.code in (STRUCT, UNION):
        walk(rows, f.type, cbyte, nbyte, p, skip)
    else:
        scalar(rows, parent, f, f.type, cbyte, nbyte, 1, 0, 0, p)


def array(rows, parent, f, t, cbyte, nbyte, p, skip):
    s = strip(t)
    lo, hi = s.range()
    count = hi - lo + 1
    if count <= 0:
        return
    et = s.target()
    e = strip(et)
    cs, ns = L.cl(et)[0], e.sizeof
    if e.code in (STRUCT, UNION):
        for i in range(count):
            walk(rows, et, cbyte + i * cs, nbyte + i * ns, '%s[%d]' % (p, i), skip)
    elif e.code == ARRAY:
        for i in range(count):
            array(rows, parent, f, et, cbyte + i * cs, nbyte + i * ns, p, skip)
    else:
        scalar(rows, parent, f, et, cbyte, nbyte, count, cs, ns, p)


def pick(rows, s, cbyte, nbyte, path, skip):
    fields = s.fields()
    names = [f.name for f in fields]
    if 'owner' in names and 'hit_grabbed_victim_only' in names:
        leaf(rows, 'OWNER', cbyte, nbyte, 1, path)
        return
    if path.endswith('ecb_source'):  # joints (fighters; pointers the game keeps) or four floats, by its kind
        leaf(rows, 'ECB', cbyte, nbyte, 1, path)
        return
    view = None
    for pat, v in VIEW:
        if re.search(pat, path):
            view = names.index(v) if isinstance(v, str) else v
    if view is None:  # the view with the most detail
        def fine(f):
            r = []
            member(r, s, f, 0, 0, path, ())
            return len(r)
        view = max(range(len(fields)), key=lambda i: fine(fields[i]))
        if len(fields) > 1:
            views.setdefault(re.sub(r'\d+', '#', path), names[view])
    f = fields[view]
    member(rows, s, f, cbyte, nbyte, path + ('.' + f.name if f.name else ''), skip)


views = {}
SIZE = {'RAW': (1, 1), 'SW2': (2, 2), 'SW4': (4, 4), 'SW8': (8, 8), 'REV': (1, 1), 'PTR': (4, 8), 'FN': (4, 8)}


def merge(rows):
    # eight one-bit fields of a whole byte
    out, i = [], 0
    while i < len(rows):
        run = rows[i:i + 8]
        r = run[0]
        if r['kind'] in ('BITLE', 'BITBE') and r['c'] % 8 == 0 and r['n'] % 8 == 0 and len(run) == 8 and \
                all(x['kind'] == r['kind'] and x['w'] == 1 and x['c'] == r['c'] + k and x['n'] == r['n'] + k
                    for k, x in enumerate(run)):
            out.append(dict(kind='REV' if r['kind'] == 'BITLE' else 'RAW', c=r['c'] // 8, n=r['n'] // 8, count=1,
                            path=r['path'], w=0))
            i += 8
            continue
        out.append(r)
        i += 1
    rows, out = out, []
    for r in rows:
        p = out[-1] if out else None
        if p and p['kind'] == r['kind'] and r['kind'] in SIZE and r['kind'] not in ('PTR', 'FN', 'JOBJ', 'OBJ'):
            cs, ns = SIZE[r['kind']]
            if r['c'] == p['c'] + p['count'] * cs and r['n'] == p['n'] + p['count'] * ns:
                p['count'] += r['count']
                continue
        out.append(dict(r))
    return out


def name_check(rows, base=0):
    """Members named for their console offset (x1868_source) must be where the model puts them."""
    bad = 0
    for r in rows:
        m = re.search(r'\.x([0-9A-Fa-f]{3,4})(?:_\w+)?$', r['path'])
        if m and not r['w'] and r['path'].count('.') <= 2 and int(m[1], 16) > 0x200:
            if int(m[1], 16) != r['c'] + base:
                bad += 1
                print('  name/offset', r['path'], hex(r['c'] + base))
    return bad


out = ['/* Generated by tools/tmce/gen_console_tables.py from the native library\'s debug info; do not edit.',
       ' * {console place, native place, count, how, bits}: see mu_tmce_console.c. Places are bytes, or bits for BIT rows. */', '']


def emit(name, rows):
    rows = merge(rows)
    out.append('static const ConRow %s[] = {' % name)
    line = '   '
    for r in rows:
        item = ' {%#x,%#x,%d,CON_%s,%d},' % (r['c'], r['n'], r['count'], r['kind'], r['w'])
        if len(line) + len(item) > 118:
            out.append(line)
            line = '   '
        line += item
    if line.strip():
        out.append(line)
    out.append('    {0, 0, 0, CON_END, 0}\n};')
    return rows


def find(name):
    for n in (name, 'struct ' + name, 'union ' + name):
        try:
            return gdb.lookup_type(n)
        except gdb.error:
            pass
    raise SystemExit('missing type ' + name)


def table(name, tname, skip=()):
    t = find(tname)
    rows = []
    walk(rows, t, 0, 0, '', skip)
    rows = emit('con_' + name, rows)
    out.append('_Static_assert(sizeof(%s) == %#x, "%s changed: run tools/tmce/gen_console_tables.py");' %
               (tname, strip(t).sizeof, tname))
    print(name, 'rows', len(rows), 'console', hex(L.cl(t)[0]), 'native', hex(strip(t).sizeof), 'misnamed', name_check(rows))
    return t


def variants(name, t, field):
    f = [x for x in strip(t).fields() if x.name == field][0]
    u = strip(f.type)
    names = []
    for m in u.fields():
        if not m.name or m.name == '_':
            continue
        s = strip(m.type)
        if name == 'mv' and s.code == UNION:
            for v in s.fields():
                if v.name:
                    rows = []
                    member(rows, s, v, 0, 0, '.%s.%s' % (m.name, v.name), ())
                    names.append(('%s_%s' % (m.name, v.name), rows))
            continue
        rows = []
        member(rows, u, m, 0, 0, '.' + m.name, ())
        names.append((m.name, rows))
    return names, L.cl(f.type)[0], u.sizeof


ft = table('fighter', 'Fighter', ('.u', '.mv'))
it = table('item', 'Item', ('.xDD4_itemVar',))
table('player', 'StaticPlayer')
table('coll', 'CollData')
table('itemlink', 'ItemLink')
table('camera', 'CmSubject')

for name, t, field in (('u', ft, 'u'), ('iv', it, 'xDD4_itemVar')):
    vs, cs, ns = variants(name, t, field)
    for v, rows in vs:
        emit('con_%s_%s' % (name, v), rows)
    print(name, len(vs), 'views', hex(cs), hex(ns))
    out.append('#define CON_%s_VIEWS(X) %s' % (name.upper(), ' '.join('X(%s)' % v for v, _ in vs)))

vs, cs, ns = variants('mv', ft, 'mv')
plain = 0
kept = []
for v, rows in vs:
    rows = [r for r in rows if r['c'] < (72 * 8 if r['w'] else 72)]
    rows = [r for r in rows if 'pad' not in r['path'] and 'filler' not in r['path']]
    if all(r['kind'] == 'SW4' and r['c'] == r['n'] for r in rows):
        plain += 1
        continue
    emit('con_mv_' + v, rows)
    kept.append(v)
print('mv', len(vs), 'views,', plain, 'plain words; others:', ' '.join(kept))
out.append('#define CON_MV_VIEWS(X) %s' % ' '.join('X(%s)' % v for v in kept))

print('union views:', views)
for e in errors:
    print('ERROR', e)
if errors:
    raise SystemExit(1)
open(OUT, 'w', newline='\n').write('\n'.join(out) + '\n')
