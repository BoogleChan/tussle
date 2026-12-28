# tot2.py: tot.py's totals, compact: log slot kind frames depth turn topscale pose jpos scale (before in brackets where it differs)
import subprocess,re,sys
for l in subprocess.run([sys.executable,"tot.py"],capture_output=True,text=True).stdout.splitlines():
    n=re.findall(r'-?\d+',l)
    if len(n)<16: continue
    v=n[5:]; names=["depth","turn","tsc","pose","jpos","sc"]
    print(n[1],"s"+n[2],"k"+n[3],n[4]," ".join("%s %s%s"%(names[i],v[2*i],"" if v[2*i]==v[2*i+1] else "[%s]"%v[2*i+1]) for i in range(6)))
