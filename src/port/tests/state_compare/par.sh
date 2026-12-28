#!/bin/bash
# par.sh <log> ... : batch.sh on the logs, two at a time (the disk is small)
cd $HOME/work; i=0
for d in "$@"; do ./batch.sh $d & i=$((i+1)); [ $((i % 2)) = 0 ] && wait; done; wait
