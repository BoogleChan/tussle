#!/bin/bash
# The preview's frames 77..175 of Game_20250930T040726 against "start of match PS.dff" (recording frame r = replay r + 76).
mkdir -p /tmp/rec/p
cd $HOME/work && R=$HOME/mnt/slippi-crt-recomp/old-build   # disc files, main.dol and replays (since 2026-12-18)
DFF=/tmp/rec/preview_ps_60.dff DFF_FROM=77 DFF_N=99 ./probe $R/model_files $R/game/build/main.dol $R/replays/Game_20250930T040726.slp /tmp/rec/p 60 180 > /dev/null 2>&1
cd /tmp/rec && python3 $HOME/work/rec/inline_dl.py preview_ps_60.dff preview_ps_77i.dff >/dev/null && python3 $HOME/work/rec/gxdraws_key.py preview_ps_77i.dff 0 98 prev_77.pkl >/dev/null
python3 $HOME/work/rec/compare.py rec_start.pkl prev_77.pkl 1
