#!/usr/bin/env bash
# Grit: the extra checks that need Linux (or WSL), on top of python tools/build_all.py.
#
#   tools/check_linux.sh        DSP tests under ASan/UBSan, native .so of both plugins, arm32 libc-import check,
#                               end-to-end test of the real libraries (programs, samples, machines, the input bus,
#                               recording, state)
#
# Run tools/build_all.py first (it generates the parameter/program headers and the samples, and makes the arm32 builds
# this inspects). Needs g++, readelf and python3; zig from the SDK, from $ZIG, or ~/mftools/zigpkg/ziglang/zig.
# The SDK is two folders up (<sdk>/plugins/Grit) or $MPC_SDK.
set -euo pipefail
PROJ="$(cd "$(dirname "$0")/.." && pwd)"
PROJIN="$PROJ/Grit In"
SDK="${MPC_SDK:-$(cd "$PROJ/../.." && pwd)}"
cd "$PROJ"
ZIG="${ZIG:-$(command -v zig || echo "$HOME/mftools/zigpkg/ziglang/zig")}"
[ -n "${PYLIB:-}" ] && export PYTHONPATH="$PYLIB${PYTHONPATH:+:$PYTHONPATH}"
[ -d "$HOME/mftools/pylib" ] && export PYTHONPATH="$HOME/mftools/pylib${PYTHONPATH:+:$PYTHONPATH}"
ZIGARG=(); [ -x "$ZIG" ] && ZIGARG=(--zig "$ZIG")
[ -f "$SDK/tools/build.py" ] || { echo "No MPC Plugin SDK at $SDK (set MPC_SDK)"; exit 1; }

echo "== parameters, built-in programs, built-in samples"
python3 tools/gen_params.py
python3 tools/factory.py
python3 tools/make_content.py

echo "== DSP tests (ASan/UBSan)"
mkdir -p build/linux
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -DGR_ASAN -Wall -Wextra -Wshadow -Werror \
    -Isrc tests/dsp_test.cpp -o build/linux/dsp_test_asan
./build/linux/dsp_test_asan > build/linux/dsp_test_asan.log || { cat build/linux/dsp_test_asan.log; exit 1; }
echo "ok"

echo "== arm32 imports that pass structs to libc (the DualBank fstat lesson)"
for pair in "grit:$PROJ/build" "grit-in:$PROJIN/build"; do
  slug="${pair%%:*}"; dir="${pair#*:}"
  ARM32=$(find "$dir" -name "$slug-arm32.so" | head -1)
  [ -n "$ARM32" ] || { echo "no arm32 build of $slug: run python tools/build_all.py first"; exit 1; }
  if readelf --dyn-syms "$ARM32" | grep -E ' (fstat|stat|lstat|__fxstat|__xstat)' ; then
    echo "WARNING: struct-passing libc call in $slug-arm32.so"; else echo "none in $slug-arm32.so"; fi
done

echo "== native Linux .so (both plugins)"
(cd "$SDK" && python3 tools/build.py "$PROJ" --target native "${ZIGARG[@]}" >/dev/null)
(cd "$SDK" && python3 tools/build.py "$PROJIN" --target native "${ZIGARG[@]}" >/dev/null)

echo "== end-to-end: the real plugin libraries (programs, samples, machines, the input bus, recording, state)"
g++ -std=c++17 -O2 -Wall -I"$SDK/framework" -Isrc tests/plugin_e2e.cpp -ldl -lpthread -o build/linux/plugin_e2e
./build/linux/plugin_e2e "$PROJ/build/native/grit.so" "$PROJIN/build/native/grit-in.so"
echo "== all Linux checks passed"
