# jv.py <log suffix> <slot> <frame> <n> <joint> [fol]: one joint, native (as euler) against ours
import sys, glob, numpy as np
from lib import *
d=glob.glob("out/Game_*"+sys.argv[1])[0]; s=int(sys.argv[2]); f0=int(sys.argv[3]); n_=int(sys.argv[4]); J=int(sys.argv[5]); fol=int(sys.argv[6]) if len(sys.argv)>6 else 0
z=np.load(d+"/ft_%d_%d.npz"%(s,fol)); fr=z["frames"]; i=np.searchsorted(fr,f0)
def toeul(R): return np.round([np.arctan2(R[2,1],R[2,2]), -np.arcsin(np.clip(R[2,0],-1,1)), np.arctan2(R[1,0],R[0,0])],3)
for k in range(i,min(len(fr),i+n_)):
    Rn=local_rot(z["nfl"][k:k+1,J:J+1], z["nf"][k:k+1,J:J+1])[0,0]
    print(int(fr[k]), aname(0,z["action"][k]), z["af"][k], "N", toeul(Rn), "q" if z["nfl"][k,J]&0x20000 else "e", "O", np.round(z["of"][k,J,:3],3))
