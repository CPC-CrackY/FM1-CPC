#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# The YM6 files that tests/host/ym6_test.c writes (NAME.ym and NAME.ref, the frames the player's replay gave),
# read back by tools/ym6tool.py, which was written from the file format and not from the firmware: every file
# must validate (--strict), and its frames, loop frame, clock and rate must be those of the replay.
#   tests/ym6_check.sh DIR
set -eu
DIR="$1"
TOOL="$(dirname "$0")/../tools/ym6tool.py"
PY=python3
command -v $PY >/dev/null 2>&1 || { echo "skip: no python3"; exit 0; }
fail=0
n=0
for f in "$DIR"/*.ym; do
    [ -e "$f" ] || { echo "FAIL: no .ym files in $DIR"; exit 1; }
    b="${f%.ym}"
    n=$((n + 1))
    if ! $PY "$TOOL" validate --strict "$f" >"$b.out" 2>&1; then
        echo "FAIL $f: does not validate"
        cat "$b.out"
        fail=1
        continue
    fi
    $PY "$TOOL" dump --raw --header "$f" >"$b.dump"
    if ! cmp -s "$b.dump" "$b.ref"; then
        echo "FAIL $f: ym6tool's frames are not the replay's"
        diff "$b.dump" "$b.ref" | head -6
        fail=1
        continue
    fi
    $PY "$TOOL" info --kv "$f" >"$b.kv"
    head -1 "$b.ref" | tr ' ' '\n' | while read -r kv; do
        grep -qx "$kv" "$b.kv" || { echo "FAIL $f: info lacks $kv"; exit 1; }
    done || fail=1
done
# the tool's other commands, on the tiny file: a range of the dump, a WAV of the A (440 Hz) that the song plays
if [ -e "$DIR/tiny.ym" ]; then
    [ "$($PY "$TOOL" dump "$DIR/tiny.ym" --from 1 --to 2 | wc -l)" -eq 2 ] || { echo "FAIL dump range"; fail=1; }
    $PY "$TOOL" wav "$DIR/tiny.ym" "$DIR/tiny.wav" --loops 24 >/dev/null || fail=1
    $PY - "$DIR/tiny.wav" <<'EOF' || fail=1
import sys, wave, array
w = wave.open(sys.argv[1])
assert (w.getnchannels(), w.getsampwidth(), w.getframerate()) == (1, 2, 44100), "wav format"
s = array.array("h", w.readframes(w.getnframes()))
assert len(s) > 40000, "length %d" % len(s)
cross = sum(1 for a, b in zip(s, s[1:]) if a < 0 <= b)
hz = cross * 44100.0 / len(s)
assert 425 < hz < 455, "pitch %.1f Hz" % hz
EOF
    [ -e "$DIR/tiny.wav" ] && rm -f "$DIR/tiny.wav"
    # an invalid file: truncated, the end mark and most of the frames gone
    head -c 60 "$DIR/tiny.ym" >"$DIR/bad.ym"
    if $PY "$TOOL" validate "$DIR/bad.ym" >/dev/null 2>&1; then echo "FAIL: a truncated file validates"; fail=1; fi
    rm -f "$DIR/bad.ym"
fi
rm -f "$DIR"/*.out "$DIR"/*.dump "$DIR"/*.kv
[ $fail -eq 0 ] && echo "  ok: $n YM6 files validated and tied to the replay"
exit $fail
