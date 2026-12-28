#!/bin/bash
# setup.sh: after the workspace's /tmp is cleared, put back what the FIFO comparison needs:
# wiikit's gxdump/gxrecord/wiitex in /tmp/wk (addresses widened to 64 MB for the preview's 48 MB RAM),
# the match recordings in /tmp/rec, and the game side's draw lists (rec_*.pkl).
mkdir -p /tmp/wk /tmp/rec /tmp/out
[ -f /tmp/wk/gxdump/gxdump.py ] || { cp -r $HOME/mnt/wiikit/tools/gxdump $HOME/mnt/wiikit/tools/gxrecord $HOME/mnt/wiikit/tools/wiitex /tmp/wk/ && rm -rf /tmp/wk/*/__pycache__ && sed -i 's/0x01FFFFFF/0x03FFFFFF/g; s/32 << 20/64 << 20/g' /tmp/wk/gxrecord/*.py; }
for f in "start of match PS" "MARTH combo ps" "FoD fox marth"; do [ -f "/tmp/rec/$f.dff" ] || cp "$HOME/mnt/recordings/melee/replays/$f.dff" /tmp/rec/; done
cd /tmp/rec
[ -f rec_start.pkl ] || python3 $HOME/work/rec/gxdraws_key.py "start of match PS.dff" 1 99 rec_start.pkl >/dev/null
[ -f rec_combo.pkl ] || python3 $HOME/work/rec/gxdraws_key.py "MARTH combo ps.dff" 1 99 rec_combo.pkl >/dev/null
echo setup done
# the state logs moved to D: (spill.sh): their links back into /tmp/out
for d in $HOME/mnt/claude/slippi-crt-recomp-work/out/Game_*; do n=$(basename $d); [ -e /tmp/out/$n ] || ln -s $d /tmp/out/$n; done
