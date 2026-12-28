# READY TO FIGHT's letters from the select's own banner model (MnSlChr.usd, an I4 picture over 300 wide), into media.js as
# MED.ready: a white PNG with the letters as its alpha, READY's 165 columns only (mncharsel.c, mu_ready_draw)
import sys,base64,io,json
sys.dont_write_bytecode=True
sys.path.insert(0,'tools/melee_mockup')
import numpy as np
from PIL import Image
from pack import Files
a=Files(folder='old-build/model_files').archive('MnSlChr.usd')
r=a.roots['MnSelectChrDataTable']
for o in range(0x10,0xA0,0x10):
    try: a.tree(*[a.u32(r+o+4*i) for i in range(4)])
    except Exception as e: print(hex(o),e)
hit=[i for i in a.imgs if i['w']>=300]
print([(i['w'],i['h'],i['fmt']) for i in hit])
L=np.asarray(hit[0]['rgba'])[:,:165,0].astype(np.uint8)
o=np.full(L.shape+(4,),255,np.uint8); o[...,3]=L
b=io.BytesIO(); Image.fromarray(o).save(b,'PNG')
p='mockups/spectate-window/media.js'; s=open(p,encoding='utf-8').read()
m=json.loads(s[len('window.MED='):].rstrip().rstrip(';')); m['ready']=base64.b64encode(b.getvalue()).decode()
open(p,'w',encoding='utf-8').write('window.MED='+json.dumps(m,separators=(',',':'))+';')
Image.fromarray(o).resize((660,48)).save('mockups/spectate-window/_r.png')
