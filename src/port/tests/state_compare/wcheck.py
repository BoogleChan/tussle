import sys, numpy as np
from lib import *
# world position of a joint, native (clean) against ours, over the frames of some actions
def world_off(L, s, actions, joint):
    d = "out/" + L; z = np.load(d + "/ft_%d_0.npz" % s)
    k = np.isin(z["action"], actions)
    if not k.any(): return None
    wn = z["nf"][k][:, joint, 10:].reshape(-1, 3, 4); wo = z["of"][k][:, joint, 10:].reshape(-1, 3, 4); clean = (z["nfl"][k][:, joint] & 0x40) == 0
    dp = np.linalg.norm(wn[:, :, 3] - wo[:, :, 3], axis=1)[clean]; dz = np.abs(wn[:, 2, 3] - wo[:, 2, 3])[clean]
    return "%s slot %d actions %s joint %d: %d clean frames, world position off median %.3f max %.3f (depth part max %.3f)" % (L[-6:], s, actions, joint, clean.sum(), np.median(dp), dp.max(), dz.max())
if __name__ == "__main__":
    for L, s in (("Game_20261118T092811", 0), ("Game_20261118T092811", 1), ("Game_20261118T205233", 0), ("Game_20261118T205233", 3), ("Game_20261119T122847", 0), ("Game_20261119T122847", 3)):
        r = world_off(L, s, [239, 240, 241, 242, 243], 4)
        if r: print(r)
