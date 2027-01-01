#!/bin/sh
# Test the helper on a PC (Linux or WSL with gcc, python3 and libasound2-dev).
# No MPC or keyboard needed.
cd "$(dirname "$0")" || exit 1
out="$(mktemp -d)"
trap 'rm -r "$out"' EXIT
flags="-Wall -Wextra -Wno-unused-function -fsanitize=address,undefined"
folders="-DEFFECTS_FOLDER=\"fx\" -DEFFECTS_ROOT=\"root\""
(gcc -O2 $flags -o "$out/screens" test_screens.c -lm && "$out/screens") &
screens=$!
(gcc -O2 $flags -o "$out/levels" test_levels.c sequences.c -lm -lpthread && "$out/levels") &
levels=$!
(gcc -O1 $flags $folders -o "$out/effects" test_effects.c instruments.c notes.c \
    -ldl -lpthread && "$out/effects") &
effects=$!
(gcc -O1 $flags $folders -o "$out/instruments" test_instruments.c -ldl && "$out/instruments") &
instruments=$!
gcc -O2 $flags -o "$out/sequences" test_sequences.c && "$out/sequences" || code=1
gcc -O2 $flags -o "$out/meters" test_meters.c meters.c -lm && "$out/meters" || code=1
wait $screens || code=1
wait $levels || code=1
wait $effects || code=1
wait $instruments || code=1
# The scripts and the helper carry the same version.
if [ -f ../kompleteKontrolS61Controls.lua ]; then
    h_ver="$(sed -n 's/^#define VERSION "\(.*\)"/\1/p' version.h)"
    l_ver="$(sed -n 's/^setup.version = "\([^"]*\)".*/\1/p' ../kompleteKontrolS61Controls.lua)"
    if [ "$h_ver" != "$l_ver" ]; then
        echo "FAIL  the scripts and version.h have different versions"
        code=1
    fi
fi
exit ${code:-0}
