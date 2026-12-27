#!/usr/bin/env bash
# Offline x86 tests under ASan/UBSan (no device): the SDK front end + the real core (tests/host_test.cpp) and the parts on their own.
# The suites do not depend on each other: they are compiled and run side by side (JOBS at a time). Prints one OK per suite, 13 in all; a suite
# that fails prints its output, and the exit code is not 0.
#   tests/run.sh             all of them
#   tests/run.sh host crate  only these
set -euo pipefail
cd "$(dirname "$0")/.."
SDK="${MPC_SDK:-$HOME/mpc-plugin-builder-sdk}"
python3 tools/gen_sdk_params.py >/dev/null
SUITES="${*:-scan fetch host modes token end analysis listen export session pad_player crate library}"
docker image inspect crate-sdk-x64 >/dev/null 2>&1 || docker build -q -t crate-sdk-x64 --build-arg BASE=gcc:12 scripts >/dev/null
rm -rf build/test/docs build/test/session_export build/test/log
mkdir -p build/test/docs build/test/export build/test/log
JOBS="${JOBS:-$(( $(nproc) > 2 ? $(nproc) - 1 : 1 ))}"
status=0
case " $SUITES " in *" scan "*) python3 tests/library_scan_test.py || status=1 ;; esac
case " $SUITES " in *" fetch "*) python3 tests/fetch_retry_test.py || status=1 ;; esac
REST=$(echo " $SUITES " | sed "s/ scan / /; s/ fetch / /")
[ -z "${REST// /}" ] || docker run --rm -u "$(id -u):$(id -g)" -v "$PWD":/b -v "$SDK":/sdk:ro -w /b -e JOBS="$JOBS" crate-sdk-x64 bash -euc '
  cat > build/test/Makefile <<"M"
S = -fsanitize=address,undefined -O1 -g
T = build/test
SAMPLE = analysis listen export session pad_player spawn_io crate library
OBJ = $(SAMPLE:%=$(T)/s_%.o)
CXX17 = g++ $(S) -std=c++17
CORE = gcc $(S) -std=gnu11 -DYT_POSIX_SPAWN -Isrc/include -Isrc/dsp
# every run compiles afresh, as before: nothing here looks at dates
.PHONY: $(MAKECMDGOALS) FORCE
$(T)/core.o: FORCE ; $(CORE) -c src/dsp/yt_stream_plugin.c -o $@
$(T)/plugin.o: FORCE ; $(CXX17) -DCD_TEST -I/sdk/framework -Isrc -Isrc/include -Isrc/dsp -Isrc/sdk -c src/sdk/CrateDiggerPlugin.cpp -o $@
$(T)/host_test.o: FORCE ; $(CXX17) -Isrc -Isrc/sdk -c tests/host_test.cpp -o $@
$(T)/s_%.o: FORCE ; $(CXX17) -Wall -Wextra -Wno-unused-variable -c src/sample/$*.cpp -o $@
$(T)/t_%.o: FORCE ; $(CXX17) -Wall -Wextra -c tests/$*_test.cpp -o $@
host: $(T)/core.o $(T)/plugin.o $(T)/host_test.o $(OBJ) ; $(CXX17) -o $(T)/ctest $^ -ldl -lpthread -lm && ./$(T)/ctest
modes: ; $(CXX17) -Wall -Wextra -Isrc/sdk tests/engine_modes_test.cpp -o $(T)/modes_test && ./$(T)/modes_test
token: ; $(CORE) tests/token_env_test.c -o $(T)/token_test -ldl -lpthread -lm && ./$(T)/token_test
end: ; $(CORE) tests/stream_end_test.c -o $(T)/end_test -ldl -lpthread -lm && ./$(T)/end_test
export: $(T)/t_export.o $(OBJ) ; $(CXX17) -o $(T)/export_test $^ -lpthread && ./$(T)/export_test $(T)/export
analysis listen session pad_player crate library: %: $(T)/t_%.o $(OBJ) ; $(CXX17) -o $(T)/$@_test $^ -lpthread && ./$(T)/$@_test
FORCE:
M
  bad=0
  make -s -k -j"$JOBS" -Otarget -f build/test/Makefile "$@" > build/test/log/all.txt 2>&1 || bad=1
  cat build/test/log/all.txt
  exit $bad' _ $REST 2>&1 | tail -${TAIL:-90} || status=1
exit $status
