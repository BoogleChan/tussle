# whichjoint.py <rec.pkl> <prev.pkl> <off> <port> <key> <rec frame>: for one mesh, each matrix slot the
# game used against the preview's, and the preview joint whose view x world is nearest to each
# (ours.bin, ours.jsonl's camera), with the world-space difference.
import pickle, sys, json, numpy as np
sys.path.insert(0, "/sessions/" + __import__("os").environ["HOME"].split("/")[2] + "/work")
sys.path.insert(0, __import__("os").path.expanduser("~/work"))
from lib import Bin
R = dict(pickle.load(open(sys.argv[1], "rb"))); P = dict(pickle.load(open(sys.argv[2], "rb")))
off, port, key, r = int(sys.argv[3]), int(sys.argv[4]), sys.argv[5], int(sys.argv[6])
replay_frame = r + 76
cam = None
for l in open("p/ours.jsonl"):
    j = json.loads(l)
    if j["f"] == replay_frame: cam = j["camq"]; break
b = Bin("p/ours.bin")
rec = [x for x in b.recs[1] if x[0] == replay_frame and x[1] == port and x[2] == 0][0]
fl, f = b.joints(rec); W = f[:, 10:22].reshape(-1, 3, 4).astype(np.float64)
def look_at(eye, at):
    z = np.array(eye) - np.array(at); z /= np.linalg.norm(z); up = np.array([0, 1, 0.])
    x = np.cross(up, z); x /= np.linalg.norm(x); y = np.cross(z, x)
    M = np.zeros((3, 4)); M[0, :3], M[1, :3], M[2, :3] = x, y, z; M[:, 3] = -M[:, :3] @ np.array(eye); return M
V = look_at(cam[3:6], cam[0:3])
VW = np.array([V[:, :3] @ w[:, :3] for w in W]); VT = np.array([V[:, :3] @ w[:, 3] + V[:, 3] for w in W])
x = [d for d in R[r] if d["key"] == key][0]; y = [d for d in P[r - off] if d["key"] == key]
y = min(y, key=lambda q: max(max(abs(u - v) for u, v in zip(x["m"][i], q["m"][i])) for i in x["m"]))
for i in sorted(x["m"]):
    g = np.array(x["m"][i]).reshape(3, 4); o = np.array(y["m"][i]).reshape(3, 4)
    d = np.abs(VW - o[:, :3]).max(axis=(1, 2)) + np.abs(VT - o[:, 3]).max(axis=1)
    j = int(d.argmin())
    dw = V[:, :3].T @ (g[:, 3] - o[:, 3])   # the place's difference, in the world
    print("slot %2d: preview joint %3d (fit %.3f)  place off %.3f in the world: dx %.3f dy %.3f dz %.3f; rot off %.3f" % (i, j, d[j], np.abs(g - o).max(), dw[0], dw[1], dw[2], np.abs(g[:, :3] - o[:, :3]).max()))
