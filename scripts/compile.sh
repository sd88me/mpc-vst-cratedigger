#!/usr/bin/env bash
# Runs INSIDE the build container (see build-sdk.sh): compile the core + the SDK front end into one shared object, a file per process (JOBS at a time).
# env: CD_N (plugin name), CD_U (uid as 'C','r','D','g'), OUT, TAG, FLAGS (extra gcc flags), JOBS
set -euo pipefail
O="build/obj-$TAG"; mkdir -p "$O"; rm -f "$O"/*.o
CXX=(g++ -std=c++17 -O2 -fPIC -fvisibility=hidden -fvisibility-inlines-hidden -fno-gnu-unique -ffunction-sections -fdata-sections
  -Wall -Wextra -Wno-unused-parameter ${FLAGS:-} -I/sdk/framework -Isrc -Isrc/include -Isrc/dsp -Isrc/sdk "-DCD_NAME=\"$CD_N\"" "-DCD_UID=$CD_U")
pids=()
run() { while [ "$(jobs -rp | wc -l)" -ge "${JOBS:-2}" ]; do sleep 0.1; done; "$@" & pids+=($!); }
run "${CXX[@]}" -c src/sdk/CrateDiggerPlugin.cpp -o "$O/CrateDiggerPlugin.o"       # the longest first
run gcc -O2 -fPIC -fvisibility=hidden -std=gnu11 -DYT_POSIX_SPAWN ${FLAGS:-} -Isrc/include -Isrc/dsp -c src/dsp/yt_stream_plugin.c -o "$O/core.o"
for f in analysis export session pad_player spawn_io crate library; do run "${CXX[@]}" -c "src/sample/$f.cpp" -o "$O/$f.o"; done
run "${CXX[@]}" -O3 -ffast-math -c src/sample/listen.cpp -o "$O/listen.o"       # long sums over arrays: this lets the compiler do four at a time
for p in "${pids[@]}"; do wait "$p"; done       # any failure ends the script
"${CXX[@]}" -shared -o "$OUT" "$O"/CrateDiggerPlugin.o "$O"/{analysis,listen,export,session,pad_player,spawn_io,crate,library}.o "$O/core.o" \
  -Wl,--gc-sections -Wl,--version-script=/sdk/tools/exports.map -Wl,--exclude-libs,ALL -static-libstdc++ -static-libgcc -ldl -lpthread -lm
strip "$OUT"
echo "-- $(basename "$OUT"): highest glibc needed (arm32 must stay <= 2.32):"; readelf -V "$OUT" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -n 1
