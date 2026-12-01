#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""FM1-CPC-Tracker: the computer's side of the USB MIDI SysEx link (firmware/src/app/link.c).

    python3 tools/fm1cpc_link.py info                      what the FM-1 says about itself
    python3 tools/fm1cpc_link.py list [--all]              the song slots in use (0..255)
    python3 tools/fm1cpc_link.py export song.ym [--keep]   the YM6 file of the song now in the FM-1
    python3 tools/fm1cpc_link.py get 3 song.fm1c           a song: a slot 0..255, mem (the song being
                                                           edited) or lib0..lib7 (an instrument bank)
    python3 tools/fm1cpc_link.py put song.fm1c mem         the FM-1 loads it (a slot number: loads and saves
                                                           it there)
    python3 tools/fm1cpc_link.py delete 3

    --port TEXT      part of the name of the MIDI port to use (by default the first one that looks like an
                     FM-1 and answers)
    --sim PATH       the host simulator (build/host/drive_host) instead of a device: no MIDI needed

"export" makes the FM-1 render the song to a YM6 file (a few seconds, the player must be stopped) and reads
it back, every chunk checked by its CRC. Needs mido with python-rtmidi for a device (pip install mido
python-rtmidi). Exit status: 0 done, 1 failed, 2 usage."""
import argparse
import collections
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))     # fm1_install.py's MIDI helpers

HEAD = bytes([0x7D, 0x46, 0x44])        # non-commercial ID, "FD"
CHUNK = 512                             # LK_CHUNK
PROTO = 2
NSLOTS = 256
OBJ_MEM, OBJ_YM6, OBJ_LIB = 256, 257, 512
LIB_BANKS = 8
STATUS = {1: "bad request (or an empty slot)", 2: "not a song", 3: "no room in the FM-1's flash",
          4: "flash error", 5: "busy: stop the song on the FM-1 and try again",
          6: "the export failed (the song is too long)"}


class LinkError(Exception):
    pass


# ------------------------------------------------------------- the codec ---
def num(b):
    v = 0
    for x in reversed(b):
        v = v << 7 | (x & 127)
    return v


def put(v, k):
    return bytes((v >> (7 * i)) & 127 for i in range(k))


def pack(data):
    """8 bits into 7, the low bits first"""
    out, acc, nb = bytearray(), 0, 0
    for b in data:
        acc |= b << nb
        nb += 8
        while nb >= 7:
            out.append(acc & 127)
            acc >>= 7
            nb -= 7
    if nb:
        out.append(acc & 127)
    return bytes(out)


def unpack(data, limit):
    out, acc, nb = bytearray(), 0, 0
    for b in data:
        acc |= (b & 127) << nb
        nb += 7
        if nb >= 8:
            if len(out) < limit:
                out.append(acc & 255)
            acc >>= 8
            nb -= 8
    return bytes(out)


def crc16(data):
    """CRC-16/CCITT, poly 1021, init FFFF"""
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def target(s):
    """an object number from what the command line says"""
    t = s.lower()
    if t in ("mem", "memory"):
        return OBJ_MEM
    if t == "ym6":
        return OBJ_YM6
    m = re.fullmatch(r"lib([0-7])", t)
    if m:
        return OBJ_LIB + int(m.group(1))
    if t.isdigit() and int(t) < NSLOTS:
        return int(t)
    raise LinkError(f"{s!r} is not a song slot (0..255), mem or lib0..lib{LIB_BANKS - 1}")


# --------------------------------------------------------------- the link ---
class Link:
    """the requests over any transport with send(packet), read(timeout), close(): whole packets, F0 .. F7"""

    def __init__(self, tr):
        self.tr = tr
        self.late = {}                  # answers that came on their own (a song's load): by command

    def call(self, cmd, args=b"", timeout=5.0, tries=1):
        for attempt in range(tries):
            self.tr.send(bytes([0xF0]) + HEAD + bytes([cmd]) + args + bytes([0xF7]))
            end = time.monotonic() + timeout
            while True:
                pkt = self.tr.read(max(end - time.monotonic(), 0))
                if pkt is None:
                    break
                if len(pkt) < 7 or pkt[1:4] != HEAD or pkt[-1] != 0xF7:
                    continue
                if pkt[4] == cmd | 0x40:
                    return pkt[5], pkt[6:-1]
                self.late[pkt[4] & 0x3F] = (pkt[5], pkt[6:-1])
        raise LinkError(f"no answer to command {cmd:02X} (is it an FM-1 running FM1-CPC-Tracker?)")

    def wait_late(self, cmd, secs):
        end = time.monotonic() + secs
        while cmd not in self.late and time.monotonic() < end:
            pkt = self.tr.read(min(1.0, max(end - time.monotonic(), 0)))
            if pkt and len(pkt) >= 7 and pkt[1:4] == HEAD:
                self.late[pkt[4] & 0x3F] = (pkt[5], pkt[6:-1])

    def ok(self, cmd, args=b"", **kw):
        st, body = self.call(cmd, args, **kw)
        if st:
            raise LinkError(f"command {cmd:02X}: {STATUS.get(st, 'status %d' % st)}")
        return body

    def hello(self):
        b = self.ok(1)
        if len(b) < 11:
            raise LinkError("a short HELLO answer")
        return {"proto": b[0], "format": b[1], "slots": num(b[2:4]), "store_kib": num(b[4:6]),
                "free_kib": num(b[6:8]), "song": num(b[8:10]), "dirty": b[10],
                "version": bytes(b[11:]).decode("ascii", "replace")}

    def slots(self, every=False):
        out, first = [], 0
        while first < NSLOTS:
            b = self.ok(2, put(first, 2))
            n = b[2]
            for i in range(n):
                e = b[3 + 28 * i:3 + 28 * (i + 1)]
                if len(e) == 28 and (every or e[0]):
                    out.append((first + i, e[0], num(e[1:4]), bytes(e[4:]).decode("ascii", "replace").rstrip()))
            if not n:
                break
            first += n
        return out

    def read(self, obj, step=None):
        data, total = b"", 1
        while len(data) < total:
            b = self.ok(3, put(obj, 2) + put(len(data), 3), timeout=10.0, tries=2)
            if len(b) < 11 or num(b[0:2]) != obj or num(b[2:5]) != len(data):
                raise LinkError("READ: an answer that is not the one asked for")
            total = num(b[5:8])
            chunk = unpack(b[11:], total - len(data))
            if not chunk or crc16(chunk) != num(b[8:11]):
                raise LinkError(f"READ: a chunk at {len(data)} is damaged (CRC): try again")
            data += chunk
            if step:
                step(len(data), total)
        return data

    def write(self, obj, data, step=None):
        self.ok(4, put(obj, 2) + put(len(data), 3), timeout=10.0)
        self.late.pop(7, None)
        for off in range(0, len(data), CHUNK):
            self.ok(5, put(off, 3) + pack(data[off:off + CHUNK]), timeout=10.0, tries=3)
            if step:
                step(min(off + CHUNK, len(data)), len(data))
        if obj >= OBJ_LIB:
            return
        self.wait_late(7, 15.0)         # the FM-1 loads the song once the player has stopped
        st = self.late.pop(7, (None,))[0]
        if st is None:
            raise LinkError("the FM-1 did not say whether it loaded the song")
        if st:
            raise LinkError(f"the song was not loaded: {STATUS.get(st, 'status %d' % st)}")

    def delete(self, obj):
        self.ok(6, put(obj, 2))

    def export(self, step=None, tries=20):
        """the FM-1 renders its song to a YM6 file and sends it: (bytes, info)"""
        for _ in range(tries):
            st, b = self.call(8, timeout=90.0)
            if st != 5:
                break
            time.sleep(0.5)             # the player is running: it is being stopped
        if st:
            raise LinkError(f"EXPORT: {STATUS.get(st, 'status %d' % st)}")
        info = {"bytes": num(b[0:4]), "frames": num(b[4:8]), "loop_frame": num(b[8:12]),
                "clock": num(b[12:15]), "rate": num(b[15:17])}
        data = self.read(OBJ_YM6, step)
        if len(data) != info["bytes"]:
            raise LinkError(f"{len(data)} bytes read, {info['bytes']} announced")
        return data, info


# ------------------------------------------------------------ transports ---
class SimLink:
    """the host simulator (host/drive_host.c, its "serve" command) with the MidoLink interface"""

    def __init__(self, exe):
        if not os.path.exists(exe):
            raise LinkError(f"{exe} not found: build it with sh host/build_host.sh")
        self.dir = tempfile.mkdtemp(prefix="fm1link")
        script = os.path.join(self.dir, "serve.txt")
        with open(script, "w") as f:
            f.write("serve\n")
        self.p = subprocess.Popen([exe, script, self.dir], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.DEVNULL, text=True, bufsize=1)
        self.q = collections.deque()

    def _exchange(self, line):
        try:
            self.p.stdin.write(line + "\n")
            self.p.stdin.flush()
        except (OSError, ValueError):
            raise LinkError("the simulator has stopped")
        while True:
            ln = self.p.stdout.readline()
            if not ln:
                raise LinkError("the simulator has stopped")
            ln = ln.strip()
            if ln == ".":
                return
            if ln.startswith("M "):
                self.q.append(bytes(int(x, 16) for x in ln[2:].split()))

    def send(self, pkt):
        self._exchange(" ".join("%02X" % b for b in pkt[1:-1]))
        return True

    def read(self, timeout):
        for _ in range(max(1, min(int(timeout * 10), 200))):     # simulated time, 100 ms at a time
            if self.q:
                return self.q.popleft()
            self._exchange("wait 100")
        return self.q.popleft() if self.q else None

    def close(self):
        try:
            self.p.stdin.write("quit\n")
            self.p.stdin.close()
            self.p.wait(timeout=10)
        except Exception:
            self.p.kill()
        shutil.rmtree(self.dir, ignore_errors=True)


def open_device(backend, port=None):
    """the first MIDI port that looks like an FM-1 (or has `port` in its name) and answers HELLO"""
    from fm1_install import PORT_RE, pair_output
    outs = backend.output_names()
    names = [n for n in backend.input_names() if (port.lower() in n.lower() if port else PORT_RE.search(n))]
    for name in names:
        out = pair_output(name, outs)
        if not out:
            continue
        try:
            tr = backend.open(name, out)
        except Exception:
            continue
        link = Link(tr)
        try:
            link.hello()
            return link, name
        except LinkError:
            tr.close()
    raise LinkError("no FM-1 running FM1-CPC-Tracker answered on the MIDI ports"
                    + (f" with {port!r} in their name" if port else "")
                    + " (is it on, connected by USB, and not in the middle of an update?)")


# ------------------------------------------------------------------- CLI ---
class Bar:
    def __init__(self, out, what):
        self.out, self.what, self.last = out, what, -1

    def __call__(self, k, total):
        pc = 100 * k // total if total else 100
        if pc // 10 != self.last // 10 or k >= total:
            self.out.write(f"  {self.what} {pc}% ({k} of {total} bytes)\n")
            self.out.flush()
        self.last = pc


def run(a, link, out):
    if a.cmd == "info":
        h = link.hello()
        out.write(f"FM1-CPC-Tracker {h['version']}: link protocol {h['proto']}, song format {h['format']}, "
                  f"{h['slots']} slots\nflash store {h['store_kib']} KiB, {h['free_kib']} KiB free; "
                  f"the song in use: slot {h['song']}{' (unsaved changes)' if h['dirty'] else ''}\n")
        if h["proto"] != PROTO:
            out.write(f"(this tool speaks protocol {PROTO})\n")
    elif a.cmd == "list":
        rows = link.slots(a.all)
        for n, used, size, title in rows:
            out.write(f"{n:3d}  {size:6d}  {title if used else '-'}\n")
        out.write(f"{sum(1 for r in rows if r[1])} songs\n")
    elif a.cmd == "get":
        obj = target(a.target)
        data = link.read(obj, Bar(out, "reading"))
        with open(a.file, "wb") as f:
            f.write(data)
        out.write(f"{a.file}: {len(data)} bytes\n")
    elif a.cmd == "put":
        obj = target(a.target)
        if obj == OBJ_YM6:
            raise LinkError("the YM6 export is read only")
        with open(a.file, "rb") as f:
            data = f.read()
        link.write(obj, data, Bar(out, "writing"))
        out.write(f"{a.file} is now {a.target}\n")
    elif a.cmd == "delete":
        obj = target(a.target)
        if obj == OBJ_MEM:
            raise LinkError("the song in memory cannot be deleted: load another one")
        link.delete(obj)
        out.write(f"{a.target} deleted\n")
    elif a.cmd == "export":
        out.write("the FM-1 renders the song (a few seconds)...\n")
        out.flush()
        data, info = link.export(Bar(out, "reading"))
        with open(a.file, "wb") as f:
            f.write(data)
        if not a.keep:
            link.delete(OBJ_YM6)
        out.write(f"{a.file}: YM6, {len(data)} bytes, {info['frames']} frames at {info['rate']} Hz, "
                  f"PSG clock {info['clock']} Hz, loop at frame {info['loop_frame']}\n")


def main(argv=None, backend=None, out=sys.stdout):
    ap = argparse.ArgumentParser(prog="fm1cpc_link.py", description=__doc__.split("\n")[0])
    ap.add_argument("--port", help="part of the MIDI port's name")
    ap.add_argument("--sim", metavar="PATH", help="the host simulator, build/host/drive_host")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("info")
    sub.add_parser("list").add_argument("--all", action="store_true", help="the empty slots too")
    p = sub.add_parser("get")
    p.add_argument("target")
    p.add_argument("file")
    p = sub.add_parser("put")
    p.add_argument("file")
    p.add_argument("target")
    sub.add_parser("delete").add_argument("target")
    p = sub.add_parser("export")
    p.add_argument("file")
    p.add_argument("--keep", action="store_true", help="leave the YM6 file in the FM-1's flash")
    a = ap.parse_args(argv)
    link = None
    try:
        if a.sim:
            link = Link(SimLink(a.sim))
        else:
            if backend is None:
                try:
                    from fm1_install import MidoBackend
                    backend = MidoBackend()
                except ImportError:
                    raise LinkError("needs mido and python-rtmidi (pip install mido python-rtmidi)")
            link, name = open_device(backend, a.port)
            out.write(f"on {name}\n")
        run(a, link, out)
        return 0
    except LinkError as e:
        sys.stderr.write(f"fm1cpc_link: {e}\n")
        return 1
    except OSError as e:
        sys.stderr.write(f"fm1cpc_link: {e}\n")
        return 1
    finally:
        if link:
            link.tr.close()


if __name__ == "__main__":
    sys.exit(main())
