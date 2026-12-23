#!/usr/bin/env bash
# Offline x86 test under ASan/UBSan (no device): the SDK front end + the real core, driven by tests/host_test.cpp. Must print OK.
set -euo pipefail
cd "$(dirname "$0")/.."
SDK="${MPC_SDK:-$HOME/mpc-plugin-builder-sdk}"
python3 tools/gen_sdk_params.py >/dev/null
python3 tests/library_scan_test.py
docker image inspect crate-sdk-x64 >/dev/null 2>&1 || docker build -q -t crate-sdk-x64 --build-arg BASE=gcc:12 scripts >/dev/null
mkdir -p build/test
rm -rf build/test/docs && mkdir -p build/test/docs
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD":/b -v "$SDK":/sdk:ro -w /b crate-sdk-x64 bash -euc '
  S="-fsanitize=address,undefined -O1 -g"
  gcc $S -std=gnu11 -DYT_POSIX_SPAWN -Isrc/include -Isrc/dsp -c src/dsp/yt_stream_plugin.c -o build/test/core.o
  g++ $S -std=c++17 -DCD_TEST -I/sdk/framework -Isrc -Isrc/include -Isrc/dsp -Isrc/sdk -c src/sdk/CrateDiggerPlugin.cpp -o build/test/plugin.o
  g++ $S -std=c++17 -Isrc -Isrc/sdk -c tests/host_test.cpp -o build/test/host_test.o
  for f in analysis export session pad_player spawn_io crate library; do g++ $S -std=c++17 -c src/sample/$f.cpp -o build/test/s_$f.o; done
  g++ $S -o build/test/ctest build/test/core.o build/test/plugin.o build/test/host_test.o build/test/s_*.o -ldl -lpthread -lm
  ./build/test/ctest
  g++ $S -std=c++17 -Wall -Wextra -Isrc/sdk tests/engine_modes_test.cpp -o build/test/modes_test
  ./build/test/modes_test
  gcc $S -std=gnu11 -DYT_POSIX_SPAWN -Isrc/include -Isrc/dsp tests/token_env_test.c -o build/test/token_test -ldl -lpthread -lm
  ./build/test/token_test
  gcc $S -std=gnu11 -DYT_POSIX_SPAWN -Isrc/include -Isrc/dsp tests/stream_end_test.c -o build/test/end_test -ldl -lpthread -lm
  ./build/test/end_test
  g++ $S -std=c++17 -Wall -Wextra tests/analysis_test.cpp src/sample/analysis.cpp -o build/test/analysis_test
  ./build/test/analysis_test
  mkdir -p build/test/export
  g++ $S -std=c++17 -Wall -Wextra tests/export_test.cpp src/sample/export.cpp -o build/test/export_test
  ./build/test/export_test build/test/export
  g++ $S -std=c++17 -Wall -Wextra tests/session_test.cpp src/sample/session.cpp src/sample/analysis.cpp src/sample/export.cpp -o build/test/session_test -lpthread
  rm -rf build/test/session_export && ./build/test/session_test | tail -n 1
  g++ $S -std=c++17 -Wall -Wextra tests/pad_player_test.cpp src/sample/pad_player.cpp src/sample/session.cpp src/sample/analysis.cpp src/sample/export.cpp -o build/test/pad_player_test -lpthread
  ./build/test/pad_player_test
  g++ $S -std=c++17 -Wall -Wextra tests/crate_test.cpp src/sample/crate.cpp src/sample/session.cpp src/sample/analysis.cpp src/sample/export.cpp -o build/test/crate_test -lpthread
  ./build/test/crate_test
  g++ $S -std=c++17 -Wall -Wextra -Wno-unused-variable tests/library_test.cpp src/sample/library.cpp src/sample/crate.cpp src/sample/session.cpp src/sample/analysis.cpp src/sample/export.cpp -o build/test/library_test -lpthread
  ./build/test/library_test' 2>&1 | tail -${TAIL:-60}
