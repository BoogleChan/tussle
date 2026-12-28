#!/bin/sh
# Builds and runs the ubershader check (ubershader_check.cpp) with MinGW g++ on Windows, from src/port:
#   tests/ubershader/build_check.sh <recipes.bin or shader cache folder> [...] [--limit N]
# Needs only Windows' own Direct3D 11 (WARP) and d3dcompiler_47.dll. About 15 s to compile the ubershaders,
# then roughly 0.1-0.3 s per different shader.
set -e
out="${UBERCHECK_OUT:-${TMP:-/tmp}/ubershader_check.exe}"
g++ -std=c++17 -O1 -static -Iruntime/gx -Iruntime/ppc -Iruntime/host -Iruntime tests/ubershader/ubershader_check.cpp \
  runtime/gx/gx_shader.cpp runtime/gx/gx_ubershader.cpp -ld3d11 -ld3dcompiler_47 -ldxguid -o "$out"
"$out" "$@"
