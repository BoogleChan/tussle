import numpy as np, struct, json, os
HDR = struct.Struct("<iBBBBIiI8f")
class Bin:
    """Joint records of one side: recs[type] = list of (frame, a, b, c, id, label, n, extra, offset)."""
    def __init__(self, path):
        self.mm = np.memmap(path, dtype="<u4", mode="r")
        self.recs = {}
        raw = self.mm; size = raw.shape[0] * 4
        buf = open(path, "rb")
        import mmap
        m = mmap.mmap(buf.fileno(), 0, access=mmap.ACCESS_READ)
        off = 0
        while off < size:
            frame, typ, a, b, c, gid, label, n, *extra = HDR.unpack_from(m, off)
            self.recs.setdefault(typ, []).append((frame, a, b, c, gid, label, n, extra, (off + HDR.size) // 4))
            off += HDR.size + n * 92
        m.close(); buf.close()
    def joints(self, rec):
        n, o = rec[6], rec[8]
        w = self.mm[o:o + n * 23].reshape(n, 23)
        return w[:, 0].copy(), w[:, 1:].view("<f4")   # flags, 22 floats (rot4 scale3 trans3 mtx12)
def load_jsonl(path):
    return {json.loads(l)["f"]: json.loads(l) for l in open(path)}
def euler_mtx(r):
    """HSD_MtxSRT's rotation (Rz Ry Rx) for (..., 3) eulers -> (..., 3, 3)."""
    sx, cx = np.sin(r[..., 0]), np.cos(r[..., 0]); sy, cy = np.sin(r[..., 1]), np.cos(r[..., 1]); sz, cz = np.sin(r[..., 2]), np.cos(r[..., 2])
    m = np.empty(r.shape[:-1] + (3, 3), dtype=np.float64)
    m[..., 0, 0] = cy * cz; m[..., 0, 1] = sx * sy * cz - cx * sz; m[..., 0, 2] = cx * sy * cz + sx * sz
    m[..., 1, 0] = cy * sz; m[..., 1, 1] = sx * sy * sz + cx * cz; m[..., 1, 2] = cx * sy * sz - sx * cz
    m[..., 2, 0] = -sy; m[..., 2, 1] = sx * cy; m[..., 2, 2] = cx * cy
    return m
def quat_mtx(q):
    x, y, z, w = [q[..., i].astype(np.float64) for i in range(4)]
    m = np.empty(q.shape[:-1] + (3, 3))
    m[..., 0, 0] = 1 - 2 * (y * y + z * z); m[..., 0, 1] = 2 * (x * y - z * w); m[..., 0, 2] = 2 * (x * z + y * w)
    m[..., 1, 0] = 2 * (x * y + z * w); m[..., 1, 1] = 1 - 2 * (x * x + z * z); m[..., 1, 2] = 2 * (y * z - x * w)
    m[..., 2, 0] = 2 * (x * z - y * w); m[..., 2, 1] = 2 * (y * z + x * w); m[..., 2, 2] = 1 - 2 * (x * x + y * y)
    return m
def rot_angle_deg(Ra, Rb):
    t = np.einsum("...ij,...ij->...", Ra, Rb)
    return np.degrees(np.arccos(np.clip((t - 1) / 2, -1, 1)))
def local_rot(flags, f):
    """A side's joints' local rotation matrices: quaternion joints (JOBJ_USE_QUATERNION 0x20000) apart."""
    R = euler_mtx(f[..., 0:3].astype(np.float64))
    q = (flags & 0x20000) != 0
    if q.any(): R[q] = quat_mtx(f[q][..., 0:4])
    return R
ACTIONS = {}
_A = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "actions.json")))
def aname(kind, a):
    a = int(a)
    if a >= 341: return _A.get(str(kind), {}).get(str(a), "?") + "(%d)" % a
    return _A["co"].get(str(a), "?") + "(%d)" % a
def meta(d):
    """probe.log's per-fighter lines: {(port, follower): {hold, shield, dyn: [[..]], parents, kind, parts}}"""
    m = {}
    for l in open(d + "/probe.log"):
        w = l.split()
        if l.startswith("port "): m.setdefault((int(w[1]), int(w[3])), {})["kind"] = int(w[5])
        elif l.startswith("meta "):
            e = m.setdefault((int(w[2]), int(w[4])), {}); e["hold"] = int(w[6]); e["shield"] = int(w[8])
            e["dyn"] = [[int(x) for x in s.split()] for s in l.split("dyn", 1)[1].split("|")[1:]]
        elif l.startswith("parents "): m[(int(w[2]), int(w[4].rstrip(":")))]["parents"] = [int(x) for x in w[5:]]
        elif l.startswith("parts "): m[(int(w[2]), int(w[4].rstrip(":")))]["parts"] = [int(x) for x in w[5:]]
    return m

def extra_bones(model_files=None):
    """PlCo.dat's table of bones a fighter kind gets beside its model's (Fighter_804D6540, ftParts_800753D4): {kind: [bone, ...]}.
    Link's and Young Link's shield bone, Kirby's hat bones: no mesh of their own, numbered inside the skeleton."""
    model_files = model_files or os.environ.get("MODEL_FILES") or os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../../old-build/model_files")
    b = open(os.path.join(model_files, "PlCo.dat"), "rb").read()
    fsz, dsz, nrel, nroot, nref = struct.unpack(">5I", b[:20]); d = b[0x20:0x20 + dsz]
    rel = set(struct.unpack(">%dI" % nrel, b[0x20 + dsz:0x20 + dsz + nrel * 4]))
    root = struct.unpack(">I", b[0x20 + dsz + nrel * 4:0x20 + dsz + nrel * 4 + 4])[0]
    x14, = struct.unpack(">I", d[root + 0x14:root + 0x18]); out = {}
    for k in range(33):
        if (x14 + 4 * k) not in rel: continue
        p, = struct.unpack(">I", d[x14 + 4 * k:x14 + 4 * k + 4]); x0, n = struct.unpack(">II", d[p:p + 8])
        out[k] = sorted(d[x0 + 4 * i] for i in range(n))
    return out
