#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""tools/fm1cpc_link.py against the firmware's own link.c, in the host simulator (host/drive_host.c "serve"):
the codec, HELLO / LIST, a song in and out (to memory and to a slot), DELETE, and the YM6 export read back
over the link: it must be the file the exporter writes straight (assets/songs/neon_cpc.ym).
    python3 tests/link_test.py [build/host/drive_host]"""
import io
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import fm1cpc_link as L  # noqa: E402

SIM = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "host", "drive_host")
SONG = os.path.join(ROOT, "assets", "songs", "neon_cpc.fm1c")
YM = os.path.join(ROOT, "assets", "songs", "neon_cpc.ym")
fails = 0


def check(name, cond, extra=""):
    global fails
    print(("  ok " if cond else "FAIL ") + name + (" " + extra if extra and not cond else ""))
    fails += not cond


def cli(*args):
    out, err = io.StringIO(), io.StringIO()
    old = sys.stderr
    sys.stderr = err
    try:
        rc = L.main(["--sim", SIM, *args], out=out)
    finally:
        sys.stderr = old
    return rc, out.getvalue(), err.getvalue()


# the codec
data = bytes(range(256)) * 3 + b"\xff\x00\x81"
p = L.pack(data)
check("pack is 7-bit clean", all(b < 128 for b in p))
check("unpack(pack(x)) == x", L.unpack(p, len(data)) == data)
check("pack(512 bytes) is 586 bytes", len(L.pack(bytes(512))) == 586)
check("crc16 of 123456789 (CCITT-FALSE)", L.crc16(b"123456789") == 0x29B1)
check("num(put(v, 3))", L.num(L.put(0x1ABCDE, 3)) == 0x1ABCDE)
check("targets", [L.target(t) for t in ("0", "255", "mem", "lib3", "YM6")] == [0, 255, 256, 515, 257])
try:
    L.target("256")
    check("target 256 refused", False)
except L.LinkError:
    check("target 256 refused", True)

if not os.path.exists(SIM):
    print("no simulator at", SIM)
    sys.exit(2)

tmp = tempfile.mkdtemp(prefix="linktest")
f = lambda n: os.path.join(tmp, n)  # noqa: E731

rc, out, err = cli("info")
check("info", rc == 0 and "link protocol 2" in out and "256 slots" in out, out + err)

with open(SONG, "rb") as fh:
    song = fh.read()
rc, out, err = cli("put", SONG, "mem")
check("put mem", rc == 0, out + err)
rc, out, err = cli("get", "mem", f("mem.fm1c"))
check("get mem is the song put in", rc == 0 and open(f("mem.fm1c"), "rb").read() == song, out + err)

# one simulator session for the steps that must see each other (a fresh simulator is a fresh flash)
link = L.Link(L.SimLink(SIM))
try:
    link.write(5, song)
    rows = link.slots()
    check("slot 5 listed", [r[0] for r in rows] == [5] and "NEON" in rows[0][3].upper(), str(rows))
    check("slot 5 reads back", link.read(5) == song)
    link.delete(5)
    check("slot 5 deleted", link.slots() == [])
    try:
        link.read(5)
        check("reading an empty slot is refused", False)
    except L.LinkError:
        check("reading an empty slot is refused", True)
    try:
        link.write(L.OBJ_YM6, b"x")
        check("the YM6 object is read only", False)
    except L.LinkError:
        check("the YM6 object is read only", True)
    try:
        link.write(6, b"not a song at all" * 20)
        check("garbage is not a song", False)
    except L.LinkError as e:
        check("garbage is not a song", "not a song" in str(e) or "not loaded" in str(e), str(e))
    link.write(L.OBJ_LIB + 2, b"FCL1" + bytes(60))      # a bank is stored as it comes
    check("a bank reads back", link.read(L.OBJ_LIB + 2) == b"FCL1" + bytes(60))
    link.write(L.OBJ_MEM, song)
    ym, info = link.export()
    check("export: the file is the exporter's", ym == open(YM, "rb").read(), "%d bytes" % len(ym))
    check("export: the info", info["bytes"] == len(ym) and info["frames"] == 2960 and info["loop_frame"] == 384
          and info["clock"] == 1000000 and info["rate"] == 50, str(info))
    check("the export stays readable until deleted", link.read(L.OBJ_YM6) == ym)
    link.delete(L.OBJ_YM6)
    try:
        link.read(L.OBJ_YM6)
        check("a deleted export is gone", False)
    except L.LinkError:
        check("a deleted export is gone", True)
finally:
    link.tr.close()

rc2, out2, err2 = cli("export", f("cli.ym"))
check("export through the command line", rc2 == 0 and open(f("cli.ym"), "rb").read() == open(YM, "rb").read(),
      out2 + err2)
check("the file is a valid YM6", subprocess.call([sys.executable, os.path.join(ROOT, "tools", "ym6tool.py"),
                                                   "validate", "--strict", f("cli.ym")],
                                                  stdout=subprocess.DEVNULL) == 0)
rc, out, err = cli("delete", "mem")
check("the song in memory is not deletable", rc == 1 and "cannot be deleted" in err, err)

# the port search, with a fake MIDI system that is the simulator
class Backend:
    def __init__(self, names):
        self.names = names

    def input_names(self):
        return self.names

    def output_names(self):
        return self.names

    def open(self, i, o):
        return L.SimLink(SIM)


rc = L.main(["info"], backend=Backend(["Other Synth", "FM-1 MIDI 1"]), out=(o := io.StringIO()))
check("finds the FM-1 among the ports", rc == 0 and "on FM-1 MIDI 1" in o.getvalue(), o.getvalue())
sys.stderr = (e := io.StringIO())
rc = L.main(["info"], backend=Backend(["Other Synth"]), out=io.StringIO())
sys.stderr = sys.__stderr__
check("no FM-1 among the ports: an error", rc == 1 and "no FM-1" in e.getvalue(), e.getvalue())

print("link tests: %s" % ("all passed" if not fails else "%d failed" % fails))
sys.exit(1 if fails else 0)
