#!/usr/bin/env python3
"""A small varied sample of the ranked replays at huggingface.co/datasets/erickfm/melee-ranked-replays (MIT, anonymized; the
whole set is 2 TB): the first few complete replays of each character's smallest archive, reading only its first megabytes.

    python fetch_replays.py <folder> [replays a character] [MB a character]

Writes <folder>/<CHARACTER>_<n>.slp and <folder>/list.json (file, stage, characters, Slippi version, frames). Never commit them."""
import concurrent.futures as cf, io, json, os, struct, sys, tarfile, urllib.request
BASE = "https://huggingface.co"; SET = "datasets/erickfm/melee-ranked-replays"
out = sys.argv[1]; EACH = int(sys.argv[2]) if len(sys.argv) > 2 else 3; MB = int(sys.argv[3]) if len(sys.argv) > 3 else 9
os.makedirs(out, exist_ok=True)
def get(url, first=None):
    r = urllib.request.Request(url, headers={"User-Agent": "replay-sampler/1.0", **({"Range": "bytes=0-%d" % (first - 1)} if first else {})})
    with urllib.request.urlopen(r, timeout=60) as f: return f.read(first) if first else f.read()
def describe(b):
    """Stage, characters (external ids) and version from a replay's start event; None when it is not one."""
    at = b.find(b"raw[$U#l")
    if at < 0: return None
    p = at + 12
    if b[p] != 0x35: return None
    size = {b[p + 2 + i]: struct.unpack_from(">H", b, p + 3 + i)[0] for i in range(0, b[p + 1] - 1, 3)}
    p += 1 + b[p + 1]
    while p < len(b) and b[p] != 0x36:   # (the code list comes in pieces before the start event in newer files)
        if b[p] not in size: return None
        p += 1 + size[b[p]]
    if p >= len(b): return None
    g = p + 5
    return {"version": "%d.%d.%d" % tuple(b[p + 1:p + 4]), "stage": struct.unpack_from(">H", b, g + 0xE)[0],
            "characters": [b[g + 0x60 + 0x24 * i] for i in range(4) if b[g + 0x61 + 0x24 * i] != 3]}
def one(char):
    files = [x for x in json.loads(get("%s/api/%s/tree/main/%s" % (BASE, SET, char))) if x["type"] == "file" and x["path"].endswith(".tar.gz")]
    files.sort(key=lambda x: x["size"]); got = []
    for x in files[:4]:
        data = get("%s/%s/resolve/main/%s" % (BASE, SET, x["path"]), min(MB << 20, x["size"]))
        try:
            with tarfile.open(fileobj=io.BytesIO(data), mode="r|gz") as t:
                for m in t:
                    if len(got) >= EACH: break
                    if not m.isfile() or not m.name.endswith(".slp") or m.size > 20 << 20: continue
                    b = t.extractfile(m).read()
                    if len(b) < m.size: break
                    d = describe(b)
                    if not d or m.size < 600000 or any(d["stage"] == g["stage"] for g in got): continue   # (a stage each)
                    name = "%s_%d.slp" % (char, len(got))   # never the archive's own name
                    open(os.path.join(out, name), "wb").write(b)
                    got.append({"file": name, "bytes": len(b), **d})
        except (EOFError, tarfile.ReadError, OSError): pass   # the archive was cut where we stopped reading
        if len(got) >= EACH: break
    return char, got
chars = [x["path"] for x in json.loads(get("%s/api/%s/tree/main" % (BASE, SET))) if x["type"] == "directory" and x["path"] != "metadata"]
all_ = []
with cf.ThreadPoolExecutor(6) as ex:
    for char, got in ex.map(one, chars):
        all_ += got; print(char, [(g["stage"], g["characters"], g["version"]) for g in got], flush=True)
json.dump(all_, open(os.path.join(out, "list.json"), "w"), indent=1)
print(len(all_), "replays,", sum(g["bytes"] for g in all_) >> 20, "MB")
