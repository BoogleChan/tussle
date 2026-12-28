#!/bin/bash
# Builds view_test beside clip_check (after build_check.sh, with the same OBJ). Run from port/.
set -e
cd "$(dirname "$0")/../.."
O=${OBJ:-tests/event_clips/obj}
sed -n "/^\/\/ ---- Training CE's event menu: the recorded examples/,/^Outcome live_frame/p" app/launcher/launcher_host.cpp | sed '$d' > $O/clips_section.inc
[ -s $O/clips_section.inc ]
g++ -std=c++17 -O1 -w -I$O -Itests/hit_effects/stub -Itests/hit_effects -include cstddef -Iapp -Iapp/launcher -Iruntime/hle -Iruntime/gx -Iruntime/cosmetics -Iruntime/cosmetics_audio -Iruntime/host -Ithird_party -c tests/event_clips/view_test.cpp -o $O/view_test.o
LIBS=""; case "$(uname -s)" in MINGW*|MSYS*) LIBS="-lgdi32 -static";; esac
g++ $O/view_test.o $(ls $O/*.o | grep -v "view_test\|clip_check") -o $O/view_test $LIBS
echo built
